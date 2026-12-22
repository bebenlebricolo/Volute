using VoluteProtoApp.ViewModels;

namespace VoluteProtoApp;

public partial class ChartPage : ContentPage
{
    private ChartPageViewModel? _viewModel;

    public ChartPage()
    {
        InitializeComponent();
        _viewModel = BindingContext as ChartPageViewModel;
    }

    protected override void OnAppearing()
    {
        base.OnAppearing();
        if (Application.Current is null)
            return;

        Application.Current.RequestedThemeChanged -= OnRequestedThemeChanged;
        Application.Current.RequestedThemeChanged += OnRequestedThemeChanged;
        _viewModel?.ApplyTheme(Application.Current.RequestedTheme);
    }

    protected override void OnDisappearing()
    {
        if (Application.Current is not null)
            Application.Current.RequestedThemeChanged -= OnRequestedThemeChanged;

        base.OnDisappearing();
    }

    private void OnRequestedThemeChanged(object? sender, AppThemeChangedEventArgs e) =>
        _viewModel?.ApplyTheme(e.RequestedTheme);
}
