/* A commit row identifies the complete snapshot. Readers never apply an incomplete or mixed revision. */
#define SMR_RULES_KEY UINT64_C(0x534d520100000000)
enum { RULE_ROWS_PER_BATCH = 12, RULE_BATCH_MS = 50 };
typedef struct SmrRuleSnapshot {
    uint64_t bytes, hash;
    char data[SMR_CONFIG_SHARE_BYTES];
} SmrRuleSnapshot;
static SmrRuleSnapshot rule_transfer, active_rules;
static uint64_t rejected_rules;
static unsigned rule_published_rows, rule_publish_row, rule_publish_revision;
static int rule_publishing, rule_publish_failed;
static ULONGLONG rule_next_batch;

static uint64_t RuleHash(const char* data, size_t size)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < size; ++i)
        hash = (hash ^ (unsigned char)data[i]) * UINT64_C(1099511628211);
    return hash;
}

static unsigned RuleRows(uint64_t bytes)
{
    return (unsigned)((bytes + HF_SHARE_VALUE_MAX - 1) / HF_SHARE_VALUE_MAX);
}

static int PackLocalRules(HfMod* mod)
{
    size_t total = 0;
    for (size_t i = 0; i < CONFIG_COUNT; ++i)
    {
        if (i == CONFIG_MODDED) continue;
        size_t length = strlen(local_config[i]);
        if (!length || length + 1 > sizeof rule_transfer.data - total)
        {
            HF_API(mod)->log(mod, "Cannot share gameplay settings: %s is unavailable or exceeds the lobby size limit.",
                config_names[i]);
            return 0;
        }
        memcpy(rule_transfer.data + total, local_config[i], length + 1);
        total += length + 1;
    }
    rule_transfer.bytes = total;
    rule_transfer.hash = RuleHash(rule_transfer.data, total);
    return 1;
}

static void StopPublishingRules(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    if (api->share_set(mod, SMR_RULES_KEY, NULL, 0)) return;
    for (unsigned limit = RULE_ROWS_PER_BATCH; rule_published_rows && limit; --limit)
    {
        if (api->share_set(mod, SMR_RULES_KEY + rule_published_rows, NULL, 0)) break;
        --rule_published_rows;
    }
}

static void PublishHostRules(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    uint64_t commit[2];
    if (rule_publish_revision != local_config_revision ||
        (!rule_publishing && !rule_publish_failed && !api->share_get(mod, SMR_RULES_KEY, commit, sizeof commit)))
    {
        rule_publish_revision = local_config_revision;
        rule_publishing = PackLocalRules(mod);
        rule_publish_failed = !rule_publishing;
        rule_publish_row = 0;
    }
    if (rule_publish_failed)
    {
        StopPublishingRules(mod);
        return;
    }
    if (!rule_publishing) return;

    const unsigned rows = RuleRows(rule_transfer.bytes);
    for (unsigned limit = RULE_ROWS_PER_BATCH; limit; --limit)
    {
        if (rule_publish_row < rows)
        {
            size_t offset = rule_publish_row * HF_SHARE_VALUE_MAX;
            uint32_t length = (uint32_t)(rule_transfer.bytes - offset);
            if (length > HF_SHARE_VALUE_MAX) length = HF_SHARE_VALUE_MAX;
            if (api->share_set(mod, SMR_RULES_KEY + rule_publish_row + 1, rule_transfer.data + offset, length)) break;
            if (++rule_publish_row > rule_published_rows) rule_published_rows = rule_publish_row;
        }
        else if (rule_published_rows > rows)
        {
            if (api->share_set(mod, SMR_RULES_KEY + rule_published_rows, NULL, 0)) break;
            --rule_published_rows;
        }
        else
        {
            const uint64_t header[] = {rule_transfer.bytes, rule_transfer.hash};
            if (api->share_set(mod, SMR_RULES_KEY, header, sizeof header)) break;
            rule_publishing = 0;
            api->log(mod, "Shared Spend My Resources gameplay settings with the lobby.");
            return;
        }
    }
}

static int ReadHostRules(HfMod* mod, const uint64_t header[2])
{
    const HfApi* api = HF_API(mod);
    unsigned rows = RuleRows(header[0]);
    for (unsigned row = 0; row < rows; ++row)
    {
        const size_t offset = row * HF_SHARE_VALUE_MAX;
        uint32_t length = (uint32_t)(header[0] - offset);
        if (length > HF_SHARE_VALUE_MAX) length = HF_SHARE_VALUE_MAX;
        if (api->share_get(mod, SMR_RULES_KEY + row + 1, rule_transfer.data + offset, length) != length)
            return 0;
    }
    if (RuleHash(rule_transfer.data, (size_t)header[0]) != header[1]) return 0;
    rule_transfer.bytes = header[0];
    rule_transfer.hash = header[1];
    return 1;
}

static int RuleFiles(const SmrRuleSnapshot* rules, const char* files[CONFIG_COUNT])
{
    size_t offset = 0;
    for (size_t i = 0; i < CONFIG_COUNT; ++i)
    {
        if (i == CONFIG_MODDED) continue;
        const char* text = rules->data + offset;
        const char* end = memchr(text, '\0', (size_t)rules->bytes - offset);
        if (!end || end == text) return 0;
        files[i] = text;
        offset += end - text + 1;
    }
    return offset == rules->bytes;
}

static int LoadRuleFiles(HfMod* mod, const char* files[CONFIG_COUNT], size_t count, int restoring)
{
    int ok = 1;
    for (size_t i = 0; i < count; ++i)
    {
        if (i == CONFIG_MODDED) continue;
        const SmrConfigInput input = {files[i], NULL};
        char detail[256] = "";
        if (!ReloadConfig(i, detail, sizeof detail, &input))
        {
            HF_API(mod)->log(mod, "Cannot %s gameplay settings (%s): %s.",
                restoring ? "restore local" : "apply host", config_names[i], detail);
            if (!restoring) return (int)i;
            ok = 0;
        }
        else if (restoring) ApplySessionValues(i);
    }
    return ok ? CONFIG_COUNT : -1;
}

static void SwitchHostRules(HfMod* mod, int restore)
{
    const char* previous[CONFIG_COUNT] = {0}, *next[CONFIG_COUNT] = {0};
    if (!restore && !RuleFiles(&rule_transfer, next))
    {
        HF_API(mod)->log(mod, "Cannot apply host gameplay settings: invalid snapshot.");
        rejected_rules = rule_transfer.hash;
        return;
    }
    for (size_t i = 0; i < CONFIG_COUNT; ++i)
    {
        if (i == CONFIG_MODDED) continue;
        if (!local_config[i][0] || (i == CONFIG_KILLS && !kill_rewards_ready))
        {
            HF_API(mod)->log(mod, "Cannot apply host gameplay settings: local %s is not ready.", config_names[i]);
            rejected_rules = rule_transfer.hash;
            return;
        }
        previous[i] = local_config[i];
    }
    int rollback_failed = 0;
    AcquireSRWLockExclusive(&config_lock);
    AcquireSRWLockExclusive(&shop_lock);
    int safe = !shop_failed && !TransactionInProgress() && CheckoutGate() == CHECKOUT_IDLE;
    for (size_t i = 0; safe && i < CONFIG_COUNT; ++i) safe = !ConfigPurchaseHeld(i);
    if (safe)
    {
        if (!restore && SmrUsingHostConfig()) RuleFiles(&active_rules, previous);
        int loaded = LoadRuleFiles(mod, restore ? previous : next, CONFIG_COUNT, restore);
        if (loaded == CONFIG_COUNT)
        {
            if (!restore) active_rules = rule_transfer;
            InterlockedExchange(&using_host_config, !restore);
            HF_API(mod)->log(mod, "%s Spend My Resources gameplay settings.", restore ? "Restored local" : "Applied host");
        }
        else if (restore) rollback_failed = 1;
        else
        {
            rollback_failed = LoadRuleFiles(mod, previous, (size_t)loaded, !SmrUsingHostConfig()) < (int)loaded;
            rejected_rules = rule_transfer.hash;
        }
    }
    ReleaseSRWLockExclusive(&shop_lock);
    ReleaseSRWLockExclusive(&config_lock);
    if (rollback_failed) StopShop(mod, "Cannot restore gameplay settings. Restart the game to re-enable the shop.");
}

static void UpdateHostConfig(HfMod* mod)
{
    const HfApi* api = HF_API(mod);
    if (api->size < offsetof(HfApi, share_get) + sizeof api->share_get ||
        !api->session || !api->share_get || !api->share_set || !ContentCatalogueReady() || shop_failed)
        return;
    ULONGLONG now = GetTickCount64();
    if (now < rule_next_batch) return;
    rule_next_batch = now + RULE_BATCH_MS;
    HfSession session = {0};
    api->session(mod, &session);
    if (session.role != HF_SESSION_JOINER)
    {
        rejected_rules = 0;
        if (SmrUsingHostConfig() && api->game_state(mod) == HF_STATE_SHIP) SwitchHostRules(mod, 1);
        if (!InterlockedCompareExchange(&share_host_config, 0, 0) || SmrUsingHostConfig())
        {
            if (rule_publishing || rule_publish_failed || rule_published_rows) StopPublishingRules(mod);
            rule_publishing = rule_publish_failed = 0;
        }
        else if (session.role == HF_SESSION_HOST) PublishHostRules(mod);
        return;
    }

    rule_publishing = rule_publish_failed = 0;
    rule_published_rows = 0;
    if (api->game_state(mod) != HF_STATE_SHIP) return;
    uint64_t header[2];
    uint32_t size = api->share_get(mod, SMR_RULES_KEY, header, sizeof header);
    if (!size)
    {
        rejected_rules = 0;
        if (SmrUsingHostConfig()) SwitchHostRules(mod, 1);
    }
    else if (size == sizeof header && header[0] > 0 && header[0] <= sizeof rule_transfer.data &&
        (!SmrUsingHostConfig() || header[1] != active_rules.hash) && header[1] != rejected_rules &&
        ReadHostRules(mod, header))
        SwitchHostRules(mod, 0);
}
