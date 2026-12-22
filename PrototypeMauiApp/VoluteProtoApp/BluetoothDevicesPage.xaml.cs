using VoluteProtoApp.ViewModels;

namespace VoluteProtoApp;

public partial class BluetoothDevicesPage : ContentPage
{
    private readonly BluetoothDevicesViewModel _viewModel;

    public BluetoothDevicesPage(BluetoothDevicesViewModel viewModel)
    {
        _viewModel = viewModel;
        InitializeComponent();
        BindingContext = viewModel;
    }

    protected override async void OnAppearing()
    {
        base.OnAppearing();
        await _viewModel.InitializeAsync();
    }
}
