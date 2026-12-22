using Android.App;
using Android.Content.PM;
using AndroidX.Core.App;
using AndroidX.Core.Content;

namespace VoluteProtoApp;

internal static class BluetoothPermissions
{
	private const int RequestCode = 1001;
	private static TaskCompletionSource<bool>? _completionSource;

	public static Task<bool> RequestAsync(Activity activity)
	{
		var requiredPermissions = GetRequiredPermissions();
		var missingPermissions = requiredPermissions
			.Where(permission => ContextCompat.CheckSelfPermission(activity, permission) == Permission.Denied)
			.ToArray();

		if (missingPermissions.Length == 0)
			return Task.FromResult(true);

		if (_completionSource is not null)
			return _completionSource.Task;

		_completionSource = new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
		ActivityCompat.RequestPermissions(activity, missingPermissions, RequestCode);
		return _completionSource.Task;
	}

	public static void OnRequestPermissionsResult(int requestCode, Permission[] grantResults)
	{
		if (requestCode != RequestCode)
			return;

		var granted = grantResults.Length > 0 && grantResults.All(result => result == Permission.Granted);
		var completionSource = _completionSource;
		_completionSource = null;
		completionSource?.TrySetResult(granted);
	}

	private static string[] GetRequiredPermissions()
	{
		if (OperatingSystem.IsAndroidVersionAtLeast(31))
		{
			return new[]
			{
				Android.Manifest.Permission.BluetoothScan,
				Android.Manifest.Permission.BluetoothConnect
			};
		}

		return new[] { Android.Manifest.Permission.AccessFineLocation };
	}
}
