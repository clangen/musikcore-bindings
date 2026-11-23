using Microsoft.UI;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Shapes;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private const int MinimumBands = 8;
    private const int MaximumBands = 64;
    private const double BandWidth = 12;
    private const int SpectrumRows = 8;
    private const double MeterFloorDb = -54;
    private const double MeterCeilingDb = 5;
    private readonly float[] spectrumBins = new float[Musikcore.Context.SpectrumBinCount];
    private double[] spectrumLevels = [];
    private Rectangle[,] spectrumSegments = new Rectangle[0, 0];
    private int[] spectrumEdges = [];
    private uint spectrumRate;
    private Microsoft.UI.Dispatching.DispatcherQueueTimer? spectrumTimer;
    private bool spectrumPlaying;

    private void InitializeSpectrum()
    {
        UpdateSpectrumBands(MinimumBands);
        SpectrumMeter.SizeChanged += (_, args) =>
            UpdateSpectrumBands(Math.Clamp((int)(args.NewSize.Width / BandWidth), MinimumBands, MaximumBands));
        spectrumTimer = DispatcherQueue.CreateTimer();
        spectrumTimer.Interval = TimeSpan.FromMilliseconds(45);
        spectrumTimer.Tick += (_, _) => RenderSpectrum();
    }

    private void UpdateSpectrumBands(int count)
    {
        if (count == spectrumLevels.Length)
        {
            return;
        }
        spectrumLevels = new double[count];
        spectrumSegments = new Rectangle[count, SpectrumRows];
        spectrumEdges = new int[count + 1];
        spectrumRate = 0;
        SpectrumMeter.Children.Clear();
        SpectrumMeter.ColumnDefinitions.Clear();
        var green = new SolidColorBrush(ColorHelper.FromArgb(255, 184, 187, 38));
        var yellow = new SolidColorBrush(ColorHelper.FromArgb(255, 250, 189, 47));
        var red = new SolidColorBrush(ColorHelper.FromArgb(255, 251, 73, 52));
        for (int band = 0; band < count; band++)
        {
            var column = new StackPanel { Spacing = 1 };
            SpectrumMeter.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
            Grid.SetColumn(column, band);
            for (int row = SpectrumRows - 1; row >= 0; row--)
            {
                var block = new Rectangle
                {
                    Height = 2, RadiusX = 0.4, RadiusY = 0.4,
                    Fill = row == SpectrumRows - 1 ? red : row >= SpectrumRows - 3 ? yellow : green,
                    Opacity = 0.13
                };
                spectrumSegments[band, row] = block;
                column.Children.Add(block);
            }
            SpectrumMeter.Children.Add(column);
        }
    }

    private void SetSpectrumPlaying(bool playing)
    {
        spectrumPlaying = playing;
        if (playing && spectrumTimer is { IsRunning: false })
        {
            spectrumTimer.Start();
        }
    }

    private void RenderSpectrum()
    {
        uint rate = 0;
        var available = spectrumPlaying && core is not null && core.ReadSpectrum(spectrumBins, out rate) && rate != 0;
        var count = spectrumLevels.Length;
        if (available && rate != spectrumRate)
        {
            spectrumRate = rate;
            var upper = Math.Clamp((int)(11050.0 * 512 / rate), count + 1, spectrumBins.Length);
            spectrumEdges[0] = 1;
            for (int i = 1; i < count; i++)
            {
                var ideal = (int)(65 * Math.Pow(170, (double)i / count) * 512 / rate);
                // Even at wide sizes, every band samples a distinct, nonempty bin range.
                spectrumEdges[i] = Math.Clamp(ideal, spectrumEdges[i - 1] + 1, upper - (count - i));
            }
            spectrumEdges[count] = upper;
        }

        bool lit = false;
        for (int band = 0; band < count; band++)
        {
            double target = 0;
            if (available)
            {
                for (int bin = spectrumEdges[band]; bin < spectrumEdges[band + 1]; bin++)
                {
                    var dbfs = spectrumBins[bin] - 80;
                    var level = (dbfs - MeterFloorDb) / (MeterCeilingDb - MeterFloorDb);
                    target = Math.Max(target, Math.Clamp(level, 0, 1));
                }
            }

            spectrumLevels[band] = Math.Max(target, Math.Max(0, spectrumLevels[band] - 0.044));
            var active = (int)Math.Ceiling(spectrumLevels[band] * SpectrumRows);
            lit |= active != 0;
            for (int row = 0; row < SpectrumRows; row++)
            {
                var opacity = row < active ? 1.0 : 0.13;
                var segment = spectrumSegments[band, row];
                if (segment.Opacity != opacity)
                {
                    segment.Opacity = opacity;
                }
            }
        }
        if (!spectrumPlaying && !lit)
        {
            spectrumTimer?.Stop();
        }
    }

    private async void VisualizerDialog(object sender, RoutedEventArgs args)
    {
        if (core is not { } runtime)
        {
            return;
        }
        await Run(async () =>
        {
            var names = runtime.Visualizers();
            if (names.Length == 0)
            {
                await Dialog("Visualizers", "No enabled visualizer plugins found.");
                return;
            }
            var picker = new ComboBox { Header = "Visualizer", ItemsSource = names, SelectedIndex = 0, MinWidth = 240 };
            var action = await Dialog("Visualizers", picker, "Open", "Hide current");
            if (action == ContentDialogResult.Primary && picker.SelectedIndex >= 0)
            {
                runtime.ShowVisualizer(picker.SelectedIndex);
                UpdateVisualizerButton();
                visualizerStatusTimer.Start();
            }
            else if (action == ContentDialogResult.Secondary)
            {
                runtime.HideVisualizer();
                UpdateVisualizerButton();
            }
        });
    }
}
