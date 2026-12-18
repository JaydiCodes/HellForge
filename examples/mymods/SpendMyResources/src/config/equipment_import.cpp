#include "equipment_import.h"

#include <algorithm>
#include <cstdlib>
#include <map>

using hfjson::Value;

namespace
{
struct HelperField
{
    const char* weapon;
    const char* key;
    const char* component;
    const char* target;
    uint32_t offset;
    const char* type;
    bool shared;
};
static constexpr HelperField helperFields[] = {
#include "smr_equipment_helper_fields.inc"
};
using Bindings = std::map<std::string, Value>;

bool ReadJson(const std::wstring& path, const char* name, Value& root, bool optional, std::string& message)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES && optional)
    {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
        {
            root.kind = Value::Object;
            return true;
        }
    }
    std::string text, why;
    if (!hfjson::ReadFile(path, &text, &why) || !hfjson::Parse(text, &root, &why) || root.kind != Value::Object)
    {
        message = std::string(name) + ": " + (why.empty() ? "expected a JSON object" : why);
        return false;
    }
    return true;
}

bool SandboxFolder(std::wstring& folder, std::string& message)
{
    const DWORD needed = GetEnvironmentVariableW(L"HELLFORGE_SANDBOX_STATS", nullptr, 0);
    if (!needed)
    {
        const DWORD error = GetLastError();
        if (error == ERROR_ENVVAR_NOT_FOUND || error == ERROR_SUCCESS) return true;
        message = "Could not read the editor's session folder.";
        return false;
    }
    folder.resize(needed);
    const DWORD length = GetEnvironmentVariableW(L"HELLFORGE_SANDBOX_STATS", &folder[0], needed);
    if (!length || length >= needed)
    {
        message = "Could not read the editor's session folder.";
        return false;
    }
    folder.resize(length);
    return true;
}

bool ApplyJournal(const std::wstring& folder, const std::string& weapon, Value& fields, std::string& message)
{
    if (folder.empty()) return true;
    Value journal;
    if (!ReadJson(folder + L"\\changes.json", "Editor session changes", journal, true, message)) return false;
    if (journal.members.empty()) return true;
    const auto* changes = journal.Find("changes", Value::Array);
    if (!changes)
    {
        message = "Editor session changes have no changes array.";
        return false;
    }
    for (const auto& change : changes->items)
    {
        if (change.GetString("category") != "weapons" || change.GetString("target") != weapon) continue;
        const auto key = change.GetString("key");
        if (key.empty())
        {
            message = "An editor session change has no field name.";
            return false;
        }
        if (change.GetBool("remove")) fields.Erase(key);
        else if (const auto* value = change.Find("value", Value::Number)) fields.At(key) = *value;
        else
        {
            message = "Editor session change has no numeric value: " + key;
            return false;
        }
    }
    return true;
}

bool ReadChanges(const std::wstring& mods, const std::string& weapon, Value& fields, std::string& message)
{
    Value stats;
    if (!ReadJson(mods + L"\\zz.local.stats\\hellforge-stats.json", "Local Stats", stats, true, message)) return false;
    fields.kind = Value::Object;
    if (const auto* weapons = stats.Find("weapons"))
    {
        if (weapons->kind != Value::Object)
        {
            message = "Local Stats has an invalid weapons section.";
            return false;
        }
        if (const auto* saved = weapons->Find(weapon))
        {
            if (saved->kind != Value::Object)
            {
                message = "Local Stats has an invalid section for " + weapon + ".";
                return false;
            }
            fields = *saved;
        }
    }
    std::wstring sandbox;
    if (!SandboxFolder(sandbox, message) || !ApplyJournal(sandbox, weapon, fields, message)) return false;
    if (!fields.members.empty()) return true;
    message = "No saved editor changes for " + weapon + ". Apply the changes and wait for them to save.";
    return false;
}

Value RowBinding(const Value& row)
{
    Value binding;
    binding.kind = Value::Object;
    binding.At("layout") = Value::MakeNumber(std::strtoul(HF_MAPPINGS_BUILD, nullptr, 10), true);
    for (const char* key : {"offset", "type", "shared", "stat", "pick", "unlimited"})
        if (const auto* value = row.Find(key)) binding.At(key) = *value;
    if (const auto* value = row.Find("component")) binding.At("component") = *value;
    if (const auto* value = row.Find("ref")) binding.At("target") = *value;
    return binding;
}

void CollectPartRows(const Value& part, const std::string& weapon, Bindings& bindings)
{
    const auto* rows = part.Find("rows", Value::Array);
    if (!rows) return;
    for (const auto& row : rows->items)
    {
        const auto key = row.GetString("key");
        if (!key.empty() && row.GetString("cat") == "weapons" && row.GetString("target") == weapon)
            bindings[key] = RowBinding(row);
    }
}

void CollectRows(const Value& object, const std::string& weapon, Bindings& bindings)
{
    const auto* page = object.Find("page", Value::Array);
    if (!page) return;
    for (const auto& category : page->items)
    {
        const auto* parts = category.Find("subs", Value::Array);
        if (!parts) continue;
        for (const auto& part : parts->items) CollectPartRows(part, weapon, bindings);
    }
}

void AddHelperFields(const std::string& weapon, Bindings& bindings)
{
    for (const auto& field : helperFields)
    {
        if (weapon != field.weapon || bindings.count(field.key)) continue;
        Value row;
        row.kind = Value::Object;
        row.At("component") = Value::MakeString(field.component);
        row.At("ref") = Value::MakeString(field.target);
        row.At("offset") = Value::MakeNumber(field.offset, true);
        row.At("type") = Value::MakeString(field.type);
        if (field.shared) row.At("shared") = Value::MakeBool(true);
        bindings[field.key] = RowBinding(row);
    }
}

bool ReadCatalogPart(const std::wstring& folder, const char* file, const Value& index,
    const std::string& weapon, Bindings& bindings, bool& found, std::string& message)
{
    Value part;
    if (!ReadJson(folder + L"\\" + hfjson::Wide(file), file, part, false, message)) return false;
    if (part.GetNumber("format") != 2 || part.GetString("build") != index.GetString("build") ||
        part.GetString("schema") != index.GetString("schema"))
    {
        message = std::string(file) + " is from another editor catalogue. Rebuild the editor.";
        return false;
    }
    const auto* objects = part.Find("objects", Value::Array);
    if (!objects)
    {
        message = std::string(file) + " has no objects array.";
        return false;
    }
    for (const auto& object : objects->items)
        if (object.GetString("name") == weapon)
        {
            CollectRows(object, weapon, bindings);
            found = true;
            break;
        }
    return true;
}

bool ReadCatalog(const std::wstring& mods, const std::string& build, const std::string& weapon,
    Bindings& bindings, std::string& message)
{
    const auto folder = mods + L"\\hellforge-editor";
    Value index;
    if (!ReadJson(folder + L"\\editor-catalog.json", "Editor catalogue", index, false, message)) return false;
    const auto* files = index.Find("files", Value::Array);
    if (index.GetNumber("format") != 2 || index.GetString("build") != build || build != HF_MAPPINGS_BUILD ||
        index.GetString("schema").empty() || !files)
    {
        message = "The editor catalogue does not match this game and mod build. Rebuild the editor.";
        return false;
    }
    bool found = false;
    for (const char* name : {"editor-catalog-primary.json", "editor-catalog-secondary.json"})
    {
        const bool listed = std::any_of(files->items.begin(), files->items.end(),
            [&](const Value& file) { return file.kind == Value::String && file.text == name; });
        if (listed && !ReadCatalogPart(folder, name, index, weapon, bindings, found, message)) return false;
        if (found) break;
    }
    if (!found)
    {
        message = "No editor catalogue entry for " + weapon + ". Rebuild the editor.";
        return false;
    }
    AddHelperFields(weapon, bindings);
    return true;
}

bool ReadTargets(const Value& source, HfRef (&targets)[4], std::string& message)
{
    for (size_t i = 0; i < 4; ++i)
        if (const auto* value = source.Find(kEquipmentTargets[i]))
            if (!ParseEquipmentTarget(*value, static_cast<unsigned>(i), targets[i]))
            {
                message = std::string("Invalid existing target: ") + kEquipmentTargets[i];
                return false;
            }
    return true;
}

bool MergeEdit(Value& edits, const Value& next, const HfRef (&targets)[4], std::string& message)
{
    EquipmentEdit imported;
    if (!ParseEquipmentEdit(next, targets, imported, message)) return false;
    for (auto& row : edits.items)
    {
        EquipmentEdit existing;
        if (!ParseEquipmentEdit(row, targets, existing, message)) return false;
        if (EquipmentEditsMatch(existing, imported))
        {
            row = next;
            return true;
        }
    }
    if (edits.items.size() >= SMR_MAX_EQUIPMENT_EDITS)
    {
        message = "An option can have at most 256 field edits.";
        return false;
    }
    edits.items.push_back(next);
    return true;
}
}

bool ImportEquipmentChanges(const std::wstring& mods, const std::string& build, const std::string& weapon,
    const Value& bindings, Value& option, std::string& message)
{
    if (mods.empty())
    {
        message = "The HellForge mods folder is unavailable.";
        return false;
    }
    Value fields;
    Bindings catalog;
    HfRef targets[4] = {};
    if (!ReadChanges(mods, weapon, fields, message) || !ReadCatalog(mods, build, weapon, catalog, message) ||
        !ReadTargets(bindings, targets, message)) return false;
    Value draft = option;
    Value* edits = draft.Find("edits");
    if (!edits || edits->kind != Value::Array)
    {
        message = "This option has an invalid edits list.";
        return false;
    }
    for (const auto& field : fields.members)
    {
        const auto found = catalog.find(field.first);
        if (found == catalog.end())
        {
            message = "The editor catalogue has no binding for " + field.first + ".";
            return false;
        }
        Value edit;
        edit.kind = Value::Object;
        edit.At("field") = Value::MakeString(field.first);
        edit.At("operation") = Value::MakeString("set");
        edit.At("value") = field.second;
        edit.At("binding") = found->second;
        if (!MergeEdit(*edits, edit, targets, message)) return false;
    }
    option = std::move(draft);
    message = "Imported " + std::to_string(fields.members.size()) +
        " field(s). Save this file, then remove the editor changes before testing.";
    return true;
}
