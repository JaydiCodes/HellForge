using System.Globalization;
using System.Text;
using System.Text.Json;
using HellForge.Core;

if (args is not [var input, var output])
{
    Console.Error.WriteLine("Usage: JupStats <hellforge-stats.json> <output folder>");
    return 1;
}

try
{
    Generator.Write(File.ReadAllText(input), output);
    return 0;
}
catch (Exception error) when (error is IOException or InvalidDataException or JsonException)
{
    Console.Error.WriteLine($"UnBalance Pass: {error.Message}");
    return 1;
}

static class Generator
{
    static readonly CultureInfo Culture = CultureInfo.InvariantCulture;
    static readonly StatsSchema Schema = StatsSchema.Current;
    static readonly SdkMappings Mappings = SdkMappings.Current;
    static readonly ILookup<long, ulong> StratagemTypes = Mappings.Content
        .Where(c => c.Kind == "stratagems").SelectMany(c => StableIds(c).Select(id => (Stable: id, Type: c.Id)))
        .ToLookup(entry => entry.Stable, entry => entry.Type);
    static readonly Lazy<Dictionary<(string Kind, uint Row), (ulong First, ulong Second)>> References = new(ReferencePackages);

    sealed record Definition(int Section, int Target, string Key, StatsEdit Edit, int Timing, string Type, string Literal,
        uint Layout, ulong Ref, int Size, string? Component, (ulong First, ulong Second) Packages);

    static IEnumerable<long> StableIds(SdkContent content)
    {
        var marker = ", stable id ";
        var note = content.Note.LastIndexOf(marker, StringComparison.Ordinal);
        if (note >= 0 && uint.TryParse(content.Note.AsSpan(note + marker.Length), NumberStyles.AllowHexSpecifier, Culture, out var stable))
            return [stable];

        // Some catalogue rows omit the stable ID. Only the stratagem's own fields can supply it, not shared Eagle rearm fields.
        return Schema.Targets["stratagems"].GetValueOrDefault(content.Name)?.Fields
            .Where(f => (f.Key is "stratagem.cooldown" or "stratagem.max_uses") && f.Value.Kind == "StratagemDefinition")
            .Select(f => f.Value.Record).Distinct() ?? [];
    }

    static Dictionary<(string, uint), (ulong, ulong)> ReferencePackages()
    {
        using var stream = typeof(StatsSchema).Assembly.GetManifestResourceStream("HellForge.Core.mappings.references.json")
            ?? throw new InvalidDataException("The SDK reference package catalogue is missing.");
        using var document = JsonDocument.Parse(stream);
        var data = document.RootElement;
        var result = new Dictionary<(string, uint), (ulong, ulong)>();
        foreach (var row in data.GetProperty("projectiles").EnumerateArray())
            result.Add(("projectile", row.GetProperty("type").GetUInt32()), (Package(row.GetProperty("package")), 0));
        foreach (var row in data.GetProperty("explosions").EnumerateArray())
        {
            var ids = row.GetProperty("packages").EnumerateArray().Select(Package).ToArray();
            if (ids.Length > 2) throw new InvalidDataException("A reference can preflight at most two donor packages.");
            result.Add(("explosion", row.GetProperty("type").GetUInt32()), (ids.ElementAtOrDefault(0), ids.ElementAtOrDefault(1)));
        }
        return result;
    }

    static ulong Package(JsonElement value) => Convert.ToUInt64(value.GetString(), 16);

    public static void Write(string json, string output)
    {
        var sections = new List<string>();
        var targets = new List<(int Section, string Name, int TimingMask)>();
        var definitions = new List<Definition>();
        var parserSites = new Dictionary<string, string>(StringComparer.Ordinal);
        var liveSites = new Dictionary<(string? Component, ulong Ref, int Offset), string>();
        using var document = JsonDocument.Parse(json);
        foreach (var section in Properties(document.RootElement, "stats"))
        {
            if (section.NameEquals("format")) continue;
            var sectionIndex = sections.Count;
            sections.Add(section.Name);
            foreach (var target in Properties(section.Value, section.Name))
            {
                var timingMask = 0;
                var targetIndex = targets.Count;
                var targetPath = $"{section.Name} / {target.Name}";
                var targetName = Schema.TargetAliases.GetValueOrDefault(section.Name)?.GetValueOrDefault(target.Name) ?? target.Name;
                if (Schema.Targets.GetValueOrDefault(section.Name)?.GetValueOrDefault(targetName) is not { } schemaTarget)
                    throw new InvalidDataException($"{targetPath}: not a mapped target.");
                foreach (var field in Properties(target.Value, targetPath))
                {
                    var fieldPath = $"{targetPath} / {field.Name}";
                    try
                    {
                        foreach (var edit in ParseField(section.Name, target.Name, field))
                        {
                            var definition = Describe(sectionIndex, targetIndex, target.Name, field.Name, schemaTarget, edit);
                            Claim(parserSites, StatsData.ConflictKey(edit), fieldPath);
                            if (definition.Component != null)
                                Claim(liveSites, (definition.Component, definition.Ref, edit.Offset), fieldPath);
                            definitions.Add(definition);
                            timingMask |= 1 << definition.Timing;
                        }
                    }
                    catch (InvalidDataException error)
                    {
                        throw new InvalidDataException($"{fieldPath}: {error.Message}", error);
                    }
                }
                targets.Add((sectionIndex, target.Name, timingMask));
            }
        }

        // Parsing each source field retains its original menu keys, including aliases and keys that expand into multiple edits.
        // The whole file still has to pass the loader's parser and resolve to exactly the same writes.
        var parsed = StatsData.Parse(json, EntityProfile.Current, Schema);
        if (!definitions.Select(d => d.Edit).SequenceEqual(parsed))
            throw new InvalidDataException("Live definitions differ from the complete StatsData result.");

        Directory.CreateDirectory(output);
        File.WriteAllText(Path.Combine(output, "unbalance_counts.h"), FormattableString.Invariant($$"""
            #pragma once
            enum { UNBALANCE_SECTION_COUNT = {{sections.Count}}, UNBALANCE_TARGET_COUNT = {{targets.Count}} };

            """));
        File.WriteAllText(Path.Combine(output, "unbalance_stats.inc"), Generate(sections, targets, definitions));
        Report(definitions);
    }

    static IEnumerable<JsonProperty> Properties(JsonElement value, string path)
    {
        if (value.ValueKind != JsonValueKind.Object) throw new InvalidDataException($"{path}: expected an object.");
        var seen = new HashSet<string>(StringComparer.Ordinal);
        foreach (var property in value.EnumerateObject())
        {
            if (!seen.Add(property.Name)) throw new InvalidDataException($"{path} / {property.Name}: duplicate key.");
            yield return property;
        }
    }

    static IReadOnlyList<StatsEdit> ParseField(string section, string target, JsonProperty field)
    {
        if (field.NameEquals("own")) throw new InvalidDataException("Live edits use the game's shared records, not isolated copies.");
        var fieldJson = JsonSerializer.Serialize(new Dictionary<string, object>
        {
            ["format"] = 1,
            [section] = new Dictionary<string, object> { [target] = new Dictionary<string, JsonElement> { [field.Name] = field.Value } }
        });
        var parsed = StatsData.Parse(fieldJson, EntityProfile.Current, Schema);
        return parsed.Count != 0 ? parsed : throw new InvalidDataException("The stats parser retired this field.");
    }

    static void Claim<TKey>(Dictionary<TKey, string> sites, TKey site, string fieldPath) where TKey : notnull
    {
        if (!sites.TryAdd(site, fieldPath))
            throw new InvalidDataException($"This destination is also written by {sites[site]}.");
    }

    static Definition Describe(int section, int target, string menuTarget, string key, StatsTarget schemaTarget, StatsEdit edit)
    {
        if (edit.Own || edit.Expect != null || edit.RecordName != null || edit.ValueName != null)
            throw new InvalidDataException("Live definitions require direct writes to base-game destinations and values.");

        var field = schemaTarget.Fields.GetValueOrDefault(edit.Label[(menuTarget.Length + 1)..]);
        if (field == null || field.Component != edit.Component || field.Kind != edit.Kind ||
            Convert.ToUInt64(field.Resource[2..], 16) != edit.Resource || field.Record != edit.Record ||
            field.Offset != edit.Offset || field.Storage != edit.Storage || field.Shared != edit.Shared)
            throw new InvalidDataException("The resolved field does not match the StatsData destination.");

        var (type, literal) = Value(edit);
        if (edit.Kind == "EntityDelta")
            return new(section, target, key, edit, 2, type, literal, 0, 0, 0, null, default);

        var component = edit.Kind == "component" ? edit.Component : edit.Kind;
        var mapping = Mappings.Components.SingleOrDefault(c => c.Component == component);
        if (mapping == null || edit.Offset is < 0 or > ushort.MaxValue)
            throw new InvalidDataException($"No SDK layout for {component} at offset {edit.Offset}.");
        var timing = LiveApplies.Of(field)?.When switch
        {
            "now" => 1,
            "respawn" => 2,
            "mission" => 3,
            _ => throw new InvalidDataException($"No live SDK field for {component} at offset {edit.Offset} ({edit.Storage})."),
        };
        var reference = LiveRef(edit, field);
        var refKind = Mappings.FieldAt(component, edit.Offset, edit.Storage)?.Ref;
        var packages = PackagesFor(refKind, edit.Value);
        return new(section, target, key, edit, timing, type, literal, mapping.Layout, reference, SdkMappings.TypeSize(edit.Storage), component, packages);
    }

    static (ulong, ulong) PackagesFor(string? refKind, uint value)
    {
        if (value == 0 || refKind is not ("projectile" or "explosion")) return default;
        return References.Value.TryGetValue((refKind, value), out var donors) ? donors
            : throw new InvalidDataException($"Missing the reference package mapping for {refKind} {value}.");
    }

    static ulong LiveRef(StatsEdit edit, StatsField field)
    {
        if (edit.Kind == "component") return edit.Resource;
        if (edit.Kind is "StratagemDefinition" or "StratagemRearm" or "StratagemCode")
        {
            var types = StratagemTypes[edit.Record].ToArray();
            if (types.Length == 1 && (field.LiveId == null || field.LiveId == types[0])) return types[0];
            if (types.Length == 0 && field.LiveId is > 0) return field.LiveId.Value;
            throw new InvalidDataException($"No unambiguous runtime stratagem type for stable ID {edit.Record}.");
        }
        if (field.LiveId is { } liveId) return liveId;
        return edit.Record >= 0 ? (ulong)edit.Record : throw new InvalidDataException("No live table row.");
    }

    static (string Type, string Literal) Value(StatsEdit edit)
    {
        var (type, number) = edit.Storage switch
        {
            "f32" => ("F32", (double)BitConverter.UInt32BitsToSingle(edit.Value)),
            "i32" => ("I32", unchecked((int)edit.Value)),
            "u32" => ("U32", edit.Value),
            "u8" => ("U8", edit.Value),
            _ => throw new InvalidDataException($"Unsupported SDK storage {edit.Storage}."),
        };
        var literal = number.ToString("R", Culture);
        if (type == "F32" && literal.IndexOfAny(['.', 'E']) < 0) literal += ".0";
        var decoded = double.Parse(literal, Culture);
        var bits = type switch
        {
            "F32" => BitConverter.SingleToUInt32Bits((float)decoded),
            "I32" => unchecked((uint)checked((int)decoded)),
            "U8" => checked((byte)decoded),
            _ => checked((uint)decoded),
        };
        if (bits != edit.Value) throw new InvalidDataException("The SDK value would not preserve the StatsData bits.");
        return (type, literal);
    }

    static string Generate(List<string> sections, List<(int Section, string Name, int TimingMask)> targets, List<Definition> definitions)
    {
        var code = new StringBuilder("// Generated by JupStats. Edit hellforge-stats.json instead.\n");
        code.AppendLine("static const char *const kUnbalanceSections[] = {");
        foreach (var section in sections) code.AppendLine($"    {CText(section)},");
        code.AppendLine("};").AppendLine("static const UnbalanceTarget kUnbalanceTargets[] = {");
        foreach (var target in targets)
            code.AppendLine(Culture, $"    {{ {target.Section}, {CText(target.Name)}, {target.TimingMask}u }},");
        code.AppendLine("};").AppendLine("static const UnbalanceEdit kUnbalanceEdits[] = {");
        foreach (var d in definitions) AppendEdit(code, d);
        return code.AppendLine("};").ToString();
    }

    static void AppendEdit(StringBuilder code, Definition d)
    {
        var edit = d.Edit;
        var timing = d.Timing switch { 1 => "HF_APPLIES_NOW", 2 => "HF_APPLIES_RESPAWN", _ => "HF_APPLIES_MISSION" };
        var flags = edit.Shared ? "HF_LIVE_SHARED" : "0";
        code.AppendLine(Culture, $"    {{ .section = {d.Section}, .target = {d.Target}, .key = {CText(d.Key)},");
        code.AppendLine($"      .timing = {timing}, .flags = {flags}, .value = HF_{d.Type}({d.Literal}),");
        if (d.Packages.First != 0) code.AppendLine(Culture, $"      .package = 0x{d.Packages.First:X}ull,");
        if (d.Packages.Second != 0) code.AppendLine(Culture, $"      .package2 = 0x{d.Packages.Second:X}ull,");
        if (d.Component != null)
        {
            code.AppendLine(Culture, $"      .ref = 0x{d.Ref:X}ull,");
            code.AppendLine(Culture, $"      .field = {{ {CText(d.Component)}, {d.Layout}u, {edit.Offset}, {d.Size}, HF_TYPE_{d.Type}, __LINE__ }} }},");
        }
        else
        {
            code.AppendLine(Culture, $"      .stat = {{ {CText(edit.Kind)}, {CText(edit.Component)}, 0x{edit.Resource:X}ull,");
            code.AppendLine(Culture, $"                {edit.Record}ll, {edit.Offset}u, HF_TYPE_{d.Type} }} }},");
        }
    }

    static string CText(string text)
    {
        var output = new StringBuilder("\"");
        foreach (var b in Encoding.UTF8.GetBytes(text))
            if (b is >= 32 and <= 126 and not ((byte)'"' or (byte)'\\' or (byte)'?')) output.Append((char)b);
            else output.Append('\\').Append(Convert.ToString(b, 8).PadLeft(3, '0'));
        return output.Append('"').ToString();
    }

    static void Report(List<Definition> definitions)
    {
        foreach (var kind in definitions.GroupBy(d => d.Component != null))
        {
            var route = kind.Key ? "set_live" : "set_stat";
            Console.WriteLine($"{route}: {kind.Count(d => d.Timing == 1)} immediate, {kind.Count(d => d.Timing == 2)} respawn, " +
                $"{kind.Count(d => d.Timing == 3)} next mission ({kind.Count()} total).");
        }
    }
}
