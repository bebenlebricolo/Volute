using System.Globalization;
using System.Text;

namespace VoluteProtoApp.Protocol;

public static class ProtocolCodec
{
    public const int MaxCommandBytes = 128;
    public const int MaxResponseBytes = 240;

    public static byte[] EncodeCommand(string commandName, uint sequence, string? arguments = null)
    {
        ValidateName(commandName);
        if (commandName != commandName.ToUpperInvariant())
            throw new ProtocolFormatException("Command names must use their canonical uppercase wire form.");
        if (arguments is not null)
            ValidateField(arguments);

        var line = string.IsNullOrEmpty(arguments)
            ? $"CMD|{commandName}|{sequence}\n"
            : $"CMD|{commandName}|{sequence}|{arguments}\n";
        return EncodeLine(line);
    }

    public static byte[] EncodeNext(uint sequence) => EncodeLine($"NEXT|{sequence}\n");

    public static ProtocolFrame ParseFrame(string line)
    {
        if (string.IsNullOrEmpty(line))
            throw new ProtocolFormatException("The frame is empty.");

        var fields = line.Split('|');
        switch (fields[0])
        {
            case "OK":
            {
                if (fields.Length is not (3 or 4))
                    throw new ProtocolFormatException("An OK frame must contain three or four fields.");
                var name = RequireName(fields[1]);
                var sequence = ParseSequence(fields[2]);
                var payload = fields.Length == 4 ? fields[3] : string.Empty;
                ValidateField(payload);
                return ProtocolFrame.Ok(name, sequence, payload);
            }
            case "ERR":
            {
                if (fields.Length != 4)
                    throw new ProtocolFormatException("An ERR frame must contain four fields.");
                var name = RequireName(fields[1]);
                var sequence = ParseSequence(fields[2]);
                var errorCode = fields[3];
                if (string.IsNullOrWhiteSpace(errorCode))
                    throw new ProtocolFormatException("An ERR frame requires an error code.");
                ValidateField(errorCode);
                return ProtocolFrame.Error(name, sequence, errorCode);
            }
            case "EVT":
            {
                if (fields.Length != 3)
                    throw new ProtocolFormatException("An EVT frame must contain three fields.");
                var name = RequireName(fields[1]);
                var payload = fields[2];
                ValidateField(payload);
                return ProtocolFrame.Event(name, payload);
            }
            default:
                throw new ProtocolFormatException($"Unsupported inbound frame type '{fields[0]}'.");
        }
    }

    private static byte[] EncodeLine(string line)
    {
        var bytes = Encoding.ASCII.GetBytes(line);
        if (bytes.Length > MaxCommandBytes)
            throw new ProtocolFormatException($"A command frame cannot exceed {MaxCommandBytes} bytes.");
        return bytes;
    }

    private static string RequireName(string name)
    {
        if (string.IsNullOrWhiteSpace(name))
            throw new ProtocolFormatException("A frame name is required.");
        ValidateField(name);
        return name;
    }

    private static void ValidateName(string name)
    {
        if (string.IsNullOrWhiteSpace(name))
            throw new ProtocolFormatException("A command name is required.");
        ValidateField(name);
    }

    private static void ValidateField(string value)
    {
        if (value.Any(character => character is '|' or '\r' or '\n' || character >= 0x80))
            throw new ProtocolFormatException("Frame fields cannot contain pipes, CR/LF or non-ASCII characters.");
    }

    private static uint ParseSequence(string token)
    {
        if (!uint.TryParse(token, NumberStyles.None, CultureInfo.InvariantCulture, out var sequence))
            throw new ProtocolFormatException($"Invalid sequence token '{token}'.");
        return sequence;
    }
}
