using System.Text;

namespace VoluteProtoApp.Protocol;

public sealed class ProtocolLineDecoder
{
    private readonly List<byte> _line = new();
    private bool _discarding;
    private bool _pendingCarriageReturn;

    public IReadOnlyList<string> Push(ReadOnlySpan<byte> data)
    {
        var lines = new List<string>();
        foreach (var current in data)
        {
            if (_discarding)
            {
                if (current == (byte)'\n')
                    ResetLine();
                continue;
            }

            if (_pendingCarriageReturn)
            {
                if (current != (byte)'\n')
                {
                    Invalidate();
                    continue;
                }

                _pendingCarriageReturn = false;
                CompleteLine(lines);
                continue;
            }

            if (current == (byte)'\r')
            {
                _pendingCarriageReturn = true;
                continue;
            }

            if (current == (byte)'\n')
            {
                CompleteLine(lines);
                continue;
            }

            if (current == 0 || current >= 0x80 || _line.Count >= ProtocolCodec.MaxResponseBytes)
            {
                Invalidate();
                continue;
            }

            _line.Add(current);
        }

        return lines;
    }

    public void Reset()
    {
        _line.Clear();
        _discarding = false;
        _pendingCarriageReturn = false;
    }

    private void CompleteLine(List<string> lines)
    {
        if (_line.Count > 0)
            lines.Add(Encoding.ASCII.GetString(_line.ToArray()));
        _line.Clear();
    }

    private void Invalidate()
    {
        _line.Clear();
        _pendingCarriageReturn = false;
        _discarding = true;
    }

    private void ResetLine()
    {
        _line.Clear();
        _pendingCarriageReturn = false;
        _discarding = false;
    }
}
