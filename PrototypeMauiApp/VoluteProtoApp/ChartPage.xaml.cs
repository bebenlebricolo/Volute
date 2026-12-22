using VoluteProtoApp.Protocol;
using VoluteProtoApp.ViewModels;

namespace VoluteProtoApp;

public partial class ChartPage : ContentPage
{
    private readonly ChartPageViewModel _viewModel;

    public ChartPage(VoluteProtocolClient client)
    {
        _viewModel = new ChartPageViewModel(
            client,
            Application.Current?.RequestedTheme ?? AppTheme.Light);
        InitializeComponent();
        BindingContext = _viewModel;
    }

    protected override void OnAppearing()
    {
        base.OnAppearing();
        _viewModel.Attach();
        if (Application.Current is null)
            return;

        Application.Current.RequestedThemeChanged -= OnRequestedThemeChanged;
        Application.Current.RequestedThemeChanged += OnRequestedThemeChanged;
        _viewModel.ApplyTheme(Application.Current.RequestedTheme);
    }

    protected override void OnDisappearing()
    {
        _viewModel.Detach();
        if (Application.Current is not null)
            Application.Current.RequestedThemeChanged -= OnRequestedThemeChanged;

        base.OnDisappearing();
    }

    private void OnRequestedThemeChanged(object? sender, AppThemeChangedEventArgs e) =>
        _viewModel.ApplyTheme(e.RequestedTheme);
}
