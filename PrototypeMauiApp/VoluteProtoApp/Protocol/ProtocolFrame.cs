namespace VoluteProtoApp.Protocol;

public enum ProtocolFrameKind
{
    Command,
    Next,
    Ok,
    Error,
    Event
}

public sealed record ProtocolFrame(
    ProtocolFrameKind Kind,
    string Name,
    uint Sequence,
    string Payload,
    string? ErrorCode = null)
{
    public static ProtocolFrame Ok(string name, uint sequence, string payload) =>
        new(ProtocolFrameKind.Ok, name, sequence, payload);

    public static ProtocolFrame Error(string name, uint sequence, string errorCode) =>
        new(ProtocolFrameKind.Error, name, sequence, string.Empty, errorCode);

    public static ProtocolFrame Event(string name, string payload) =>
        new(ProtocolFrameKind.Event, name, 0, payload);
}

public sealed class ProtocolFormatException : Exception
{
    public ProtocolFormatException(string message)
        : base(message)
    {
    }
}

public sealed class ProtocolErrorException : Exception
{
    public ProtocolErrorException(string commandName, uint sequence, string errorCode)
        : base($"{commandName} failed with {errorCode} (SEQ {sequence}).")
    {
        CommandName = commandName;
        Sequence = sequence;
        ErrorCode = errorCode;
    }

    public string CommandName { get; }
    public uint Sequence { get; }
    public string ErrorCode { get; }
}

public sealed record ProtocolEvent(string Name, string Payload);

public sealed class ProtocolClientErrorEventArgs : EventArgs
{
    public ProtocolClientErrorEventArgs(Exception exception)
    {
        Exception = exception;
    }

    public Exception Exception { get; }
}
