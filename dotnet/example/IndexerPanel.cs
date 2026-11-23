using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Musikcore;
using Windows.Storage.Pickers;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private async void IndexerDialog(object sender, RoutedEventArgs args) => await OpenIndexerDialog();

    private async Task OpenIndexerDialog()
    {
        if (core is not { } runtime)
        {
            return;
        }

        await Run(async () =>
        {
            var paths = new ListView
            {
                Height = 215,
                SelectionMode = ListViewSelectionMode.Single,
                IsItemClickEnabled = false
            };
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(paths, "Indexed folders");
            var status = new TextBlock { TextWrapping = TextWrapping.Wrap };
            var add = new Button { Content = "Add folder" };
            var remove = new Button { Content = "Remove folder", IsEnabled = false };
            var scan = new Button { Content = "Scan now" };
            var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8 };
            buttons.Children.Add(add);
            buttons.Children.Add(remove);
            buttons.Children.Add(scan);
            var panel = new StackPanel { Spacing = 9, MinWidth = 330 };
            panel.Children.Add(new TextBlock { Text = "Folders indexed by this computer" });
            panel.Children.Add(paths);
            panel.Children.Add(buttons);
            panel.Children.Add(status);

            void UpdatePaths()
            {
                paths.ItemsSource = runtime.IndexPaths();
                scan.IsEnabled = paths.Items.Count != 0;
                status.Text = runtime.IndexerState() == IndexerState.Indexing ? "Scanning…" :
                    paths.Items.Count == 0 ? "No folders configured." : $"{paths.Items.Count} configured.";
            }

            void UpdateStatus(IndexerEvent change, int count)
            {
                status.Text = change switch
                {
                    IndexerEvent.Started => "Scanning…",
                    IndexerEvent.Progress => $"Scanning… {count:N0} processed",
                    IndexerEvent.Cancelled => $"Scan cancelled. {count:N0} processed.",
                    _ => $"Scan complete. {count:N0} updates."
                };
            }

            paths.SelectionChanged += (_, _) => remove.IsEnabled = paths.SelectedItem is string;
            add.Click += async (_, _) =>
            {
                try
                {
                    var picker = new FolderPicker();
                    WinRT.Interop.InitializeWithWindow.Initialize(picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
                    picker.FileTypeFilter.Add("*");
                    if (await picker.PickSingleFolderAsync() is { } folder)
                    {
                        runtime.AddIndexPath(folder.Path);
                        UpdatePaths();
                        runtime.Scan();
                        status.Text = "Scan requested.";
                    }
                }
                catch (Exception error)
                {
                    status.Text = error.Message;
                }
            };
            remove.Click += (_, _) =>
            {
                if (paths.SelectedItem is string path)
                {
                    try
                    {
                        runtime.RemoveIndexPath(path);
                        UpdatePaths();
                        runtime.Scan();
                        status.Text = "Folder removed. Updating the local catalog…";
                    }
                    catch (Exception error)
                    {
                        status.Text = error.Message;
                    }
                }
            };
            scan.Click += (_, _) =>
            {
                try
                {
                    runtime.Scan();
                    status.Text = "Scan requested.";
                }
                catch (Exception error)
                {
                    status.Text = error.Message;
                }
            };

            UpdatePaths();
            runtime.IndexerUpdated += UpdateStatus;
            try
            {
                await Dialog("Music folders", panel);
            }
            finally
            {
                runtime.IndexerUpdated -= UpdateStatus;
            }
        });
    }
}
