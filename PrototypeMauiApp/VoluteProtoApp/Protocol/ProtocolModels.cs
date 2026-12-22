using System.Globalization;

namespace VoluteProtoApp.Protocol;

public sealed class ProtocolResponse
{
    private IReadOnlyDictionary<string, string>? _fields;

    public ProtocolResponse(string commandName, uint sequence, string payload)
    {
        CommandName = commandName;
        Sequence = sequence;
        Payload = payload;
    }

    public string CommandName { get; }
    public uint Sequence { get; }
    public string Payload { get; }

    public IReadOnlyDictionary<string, string> Fields => _fields ??= ParseFields(Payload);

    public string GetRequiredField(string key)
    {
        if (Fields.TryGetValue(key, out var value))
            return value;
        throw new ProtocolFormatException($"The response does not contain '{key}'.");
    }

    private static IReadOnlyDictionary<string, string> ParseFields(string payload)
    {
        var fields = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var segment in payload.Split(',', StringSplitOptions.RemoveEmptyEntries))
        {
            var parts = segment.Split('=', 2);
            if (parts.Length == 2 && !string.IsNullOrWhiteSpace(parts[0]))
                fields[parts[0]] = parts[1];
        }
        return fields;
    }
}

public sealed record DeviceInfo(string ProtocolVersion, string FirmwareVersion, string HardwareName)
{
    public static DeviceInfo FromResponse(ProtocolResponse response) =>
        new(
            response.GetRequiredField("PROT"),
            response.GetRequiredField("FW"),
            response.GetRequiredField("HW"));
}

public enum WorkingMode
{
    Auto,
    Server
}

public static class WorkingModeParser
{
    public static string ToWire(WorkingMode mode) => mode switch
    {
        WorkingMode.Auto => "AUTO",
        WorkingMode.Server => "SERVER",
        _ => throw new ArgumentOutOfRangeException(nameof(mode))
    };

    public static WorkingMode Parse(string token) => token.ToUpperInvariant() switch
    {
        "AUTO" => WorkingMode.Auto,
        "SERVER" => WorkingMode.Server,
        _ => throw new ProtocolFormatException($"Unknown working mode '{token}'.")
    };
}

public sealed record DeviceStatus(
    WorkingMode Mode,
    string Temperature1Rate,
    string Temperature2Rate,
    int Temperature1Window,
    int Temperature2Window,
    bool Temperature1Smoothing,
    bool Temperature2Smoothing)
{
    public static DeviceStatus FromResponse(ProtocolResponse response) =>
        new(
            WorkingModeParser.Parse(response.GetRequiredField("MODE")),
            response.GetRequiredField("TEMP1_RATE"),
            response.GetRequiredField("TEMP2_RATE"),
            ParseInt(response.GetRequiredField("TEMP1_WINDOW")),
            ParseInt(response.GetRequiredField("TEMP2_WINDOW")),
            ParseBoolean(response.GetRequiredField("TEMP1_SMOOTH")),
            ParseBoolean(response.GetRequiredField("TEMP2_SMOOTH")));

    private static int ParseInt(string value) =>
        int.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out var result)
            ? result
            : throw new ProtocolFormatException($"Invalid integer '{value}'.");

    private static bool ParseBoolean(string value) => value switch
    {
        "0" => false,
        "1" => true,
        _ => throw new ProtocolFormatException($"Invalid boolean '{value}'.")
    };
}

public sealed record TemperatureSample(
    uint Timestamp,
    double? Probe1,
    double? Probe2,
    bool IsUncalibrated = false)
{
    public double TimestampSeconds => Timestamp * 0.25;

    public static TemperatureSample FromEvent(string payload)
    {
        var fields = payload.Split(',');
        if (fields.Length != 3)
            throw new ProtocolFormatException("EVT|TEMP requires timestamp, probe 1 and probe 2 fields.");

        return new TemperatureSample(
            ParseTimestamp(fields[0]),
            ParseTemperature(fields[1]),
            ParseTemperature(fields[2]));
    }

    public static TemperatureSample FromResponse(ProtocolResponse response, bool uncalibrated = false)
    {
        var prefix = uncalibrated ? "TUNCAL" : "TEMP";
        return new TemperatureSample(
            ParseTimestamp(response.GetRequiredField("TIMESTAMP")),
            ParseTemperature(response.GetRequiredField($"{prefix}1")),
            ParseTemperature(response.GetRequiredField($"{prefix}2")),
            uncalibrated);
    }

    private static uint ParseTimestamp(string token)
    {
        if (!uint.TryParse(token, NumberStyles.None, CultureInfo.InvariantCulture, out var timestamp)
            || timestamp > ushort.MaxValue)
            throw new ProtocolFormatException($"Invalid temperature timestamp '{token}'.");
        return timestamp;
    }

    private static double? ParseTemperature(string token)
    {
        if (string.Equals(token, "NA", StringComparison.OrdinalIgnoreCase))
            return null;

        if (!double.TryParse(token, NumberStyles.AllowDecimalPoint, CultureInfo.InvariantCulture, out var value)
            || !double.IsFinite(value))
            throw new ProtocolFormatException($"Invalid temperature '{token}'.");
        return value;
    }
}
