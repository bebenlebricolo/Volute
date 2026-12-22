namespace VoluteProtoApp.Services;

public sealed record BluetoothDeviceInfo(string Id, string Name, bool IsPaired)
{
	public string DisplayName => string.IsNullOrWhiteSpace(Name) ? Id : Name;
	public string PairingLabel => IsPaired ? "Paired" : "Nearby";
}
