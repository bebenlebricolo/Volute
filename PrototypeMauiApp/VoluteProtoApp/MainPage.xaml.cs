namespace VoluteProtoApp;

public partial class MainPage : ContentPage
{
    public MainPage()
    {
        InitializeComponent();
        ThemePicker.SelectedIndex = Application.Current?.UserAppTheme switch
        {
            AppTheme.Light => 1,
            AppTheme.Dark => 2,
            _ => 0
        };
    }

    private void OnThemeChanged(object? sender, EventArgs e)
    {
        if (Application.Current is null)
            return;

        Application.Current.UserAppTheme = ThemePicker.SelectedIndex switch
        {
            1 => AppTheme.Light,
            2 => AppTheme.Dark,
            _ => AppTheme.Unspecified
        };
    }

    private async void OnBluetoothDevicesClicked(object? sender, EventArgs e) =>
        await Shell.Current.GoToAsync("//BluetoothDevicesPage");

    private async void OnChartClicked(object? sender, EventArgs e) =>
        await Shell.Current.GoToAsync("//ChartPage");
}
