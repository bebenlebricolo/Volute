using System.Text;
using VoluteProtoApp.Protocol;

namespace VoluteProtoCore.Tests;

public sealed class ProtocolCodecTests
{
    [Test]
    public void EncodeCommand_WithAndWithoutArguments_UsesCanonicalWireFormat()
    {
        Assert.That(Encoding.ASCII.GetString(ProtocolCodec.EncodeCommand("GET_INFO", 1)), Is.EqualTo("CMD|GET_INFO|1\n"));
        Assert.That(
            Encoding.ASCII.GetString(ProtocolCodec.EncodeCommand("SET_MODE", 2, "AUTO")),
            Is.EqualTo("CMD|SET_MODE|2|AUTO\n"));
        Assert.That(Encoding.ASCII.GetString(ProtocolCodec.EncodeNext(3)), Is.EqualTo("NEXT|3\n"));
    }

    [Test]
    public void ParseFrame_AcceptsEmptyOkPayloadWithOrWithoutTrailingPipe()
    {
        var withPipe = ProtocolCodec.ParseFrame("OK|SET_WINDOW_SIZE|4|");
        var withoutPipe = ProtocolCodec.ParseFrame("OK|SET_WINDOW_SIZE|4");

        Assert.That(withPipe.Payload, Is.Empty);
        Assert.That(withoutPipe.Payload, Is.Empty);
        Assert.That(withPipe.Sequence, Is.EqualTo(4));
    }

    [Test]
    public void ParseFrame_ReadsErrorAndEventFrames()
    {
        var error = ProtocolCodec.ParseFrame("ERR|GET_TEMP|7|NOT_FOUND");
        var events = ProtocolCodec.ParseFrame("EVT|TEMP|8,23.50,NA");

        Assert.That(error.Kind, Is.EqualTo(ProtocolFrameKind.Error));
        Assert.That(error.ErrorCode, Is.EqualTo("NOT_FOUND"));
        Assert.That(events.Kind, Is.EqualTo(ProtocolFrameKind.Event));
        Assert.That(events.Name, Is.EqualTo("TEMP"));
        Assert.That(events.Payload, Is.EqualTo("8,23.50,NA"));
    }

    [Test]
    public void EncodeCommand_RejectsInvalidFieldsAndOversizedFrames()
    {
        Assert.Throws<ProtocolFormatException>(() => ProtocolCodec.EncodeCommand("get_info", 1));
        Assert.Throws<ProtocolFormatException>(() => ProtocolCodec.EncodeCommand("GET_INFO", 1, "BAD|ARGS"));
        Assert.Throws<ProtocolFormatException>(() => ProtocolCodec.EncodeCommand("GET_INFO", 1, new string('A', 128)));
    }
}

public sealed class ProtocolLineDecoderTests
{
    [Test]
    public void Push_ReassemblesPartialAndMultipleFrames()
    {
        var decoder = new ProtocolLineDecoder();

        var first = decoder.Push(Encoding.ASCII.GetBytes("OK|GET_INFO|1|PROT=1"));
        var second = decoder.Push(Encoding.ASCII.GetBytes(",FW=0.1.0,HW=PICO\nEVT|TEMP|4,23.50,NA\n"));

        Assert.That(first, Is.Empty);
        Assert.That(second, Has.Count.EqualTo(2));
        Assert.That(second[0], Is.EqualTo("OK|GET_INFO|1|PROT=1,FW=0.1.0,HW=PICO"));
        Assert.That(second[1], Is.EqualTo("EVT|TEMP|4,23.50,NA"));
    }

    [Test]
    public void Push_AcceptsCrlfAndSkipsEmptyLines()
    {
        var decoder = new ProtocolLineDecoder();

        var lines = decoder.Push(Encoding.ASCII.GetBytes("\r\nOK|GET_INFO|1|\r\n"));

        Assert.That(lines, Has.Count.EqualTo(1));
        Assert.That(lines[0], Is.EqualTo("OK|GET_INFO|1|"));
    }

    [Test]
    public void Push_DiscardsInvalidFramesAndResynchronizes()
    {
        var decoder = new ProtocolLineDecoder();

        var lines = decoder.Push(Encoding.ASCII.GetBytes("bad\rline\nOK|GET_INFO|1|\n"));

        Assert.That(lines, Has.Count.EqualTo(1));
        Assert.That(lines[0], Is.EqualTo("OK|GET_INFO|1|"));
    }

    [Test]
    public void Push_DiscardsOverlongFrameAndKeepsNextFrame()
    {
        var decoder = new ProtocolLineDecoder();
        var input = new string('A', ProtocolCodec.MaxResponseBytes + 1) + "\nOK|GET_INFO|1|\n";

        var lines = decoder.Push(Encoding.ASCII.GetBytes(input));

        Assert.That(lines, Has.Count.EqualTo(1));
        Assert.That(lines[0], Is.EqualTo("OK|GET_INFO|1|"));
    }
}
