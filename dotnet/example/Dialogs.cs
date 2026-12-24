using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Input;
using Musikcore;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private bool dialogActive;
    private bool connectingRemote;

    private async Task<ContentDialogResult> Dialog(string title, object content, string primary = "", string secondary = "")
    {
        if (dialogActive)
        {
            return ContentDialogResult.None;
        }

        dialogActive = true;
        try
        {
            return await new ContentDialog
            {
                XamlRoot = Shell.XamlRoot, RequestedTheme = ElementTheme.Dark, Title = title, Content = content,
                PrimaryButtonText = primary, SecondaryButtonText = secondary, CloseButtonText = primary.Length == 0 && secondary.Length == 0 ? "Close" : "Cancel",
                DefaultButton = primary.Length == 0 ? ContentDialogButton.Close : ContentDialogButton.Primary
            }.ShowAsync();
        }
        finally
        {
            dialogActive = false;
        }
    }

    private async void SwitchToLocal(object sender, RoutedEventArgs args)
    {
        if (core is not { IsRemote: true })
        {
            return;
        }
        await Run(async () =>
        {
            core.UseLocal();
            await ShowSelectedLibrary();
        });
    }

    private async void SwitchToRemote(object sender, RoutedEventArgs args)
    {
        if (core is null)
        {
            return;
        }
        if (core.CanUseRemote)
        {
            await Run(async () =>
            {
                core.UseRemote();
                await ShowSelectedLibrary();
            });
        }
        else if (await ServerSettings.Load() is { } saved)
        {
            await Run(() => ConnectRemote(saved, remember: false));
        }
        else
        {
            await ConfigureRemote();
        }
    }

    private void UpdateRemoteMode(ServerSettings? settings)
    {
        if (settings is null)
        {
            return;
        }
        SwitchPlayback.Visibility = Visibility.Visible;
        SwitchPlayback.Text = settings.ControlPlaybackOnServer
            ? "Stream to this computer" : "Control playback on the server";
        var icon = settings.ControlPlaybackOnServer ? "network-server" : "network-live";
        RemoteIcon.UriSource = new Uri($"ms-appx:///Assets/Fluent/{icon}.ico");
    }

    private async void ToggleServerPlayback(object sender, RoutedEventArgs args)
    {
        if (connectingRemote || core is not { } runtime)
        {
            return;
        }
        connectingRemote = true;
        try
        {
            await Run(async () =>
            {
                if (await ServerSettings.Load() is not { } saved)
                {
                    Report("Open Server settings to configure a connection first.");
                    return;
                }
                var updated = saved with { ControlPlaybackOnServer = !saved.ControlPlaybackOnServer };
                runtime.SetServerPlayback(updated.ControlPlaybackOnServer);
                UpdateRemoteMode(updated);
                if (runtime.IsRemote)
                {
                    UpdatePlayer();
                    if (page == Page.Queue)
                    {
                        await RefreshTracks();
                    }
                }
                await updated.Save();
            });
        }
        finally
        {
            connectingRemote = false;
        }
    }

    private async Task ShowSelectedLibrary()
    {
        var selected = new Microsoft.UI.Xaml.Media.SolidColorBrush(Microsoft.UI.ColorHelper.FromArgb(255, 98, 99, 46));
        var clear = new Microsoft.UI.Xaml.Media.SolidColorBrush(Microsoft.UI.Colors.Transparent);
        LocalSourceButton.Background = core!.IsRemote ? clear : selected;
        RemoteSourceButton.Background = core.IsRemote ? selected : clear;
        DismissFeedback();
        SetPage(page == Page.Queue ? Page.Queue : Page.Library);
        ResetCategoryPages();
        if (!core.IsRemote && !string.IsNullOrWhiteSpace(SearchBox.Text))
        {
            // The retained search can use the local library before the sidebar finishes loading.
            await Task.WhenAll(RefreshTracks(), RefreshLibrary(refreshTracks: false));
        }
        else
        {
            await RefreshLibrary();
        }
    }

    private async void RemoteDialog(object sender, RoutedEventArgs args) => await ConfigureRemote();

    private async Task ConfigureRemote()
    {
        if (core is null)
        {
            return;
        }
        await Run(async () =>
        {
            var saved = await ServerSettings.Load();
            var host = new TextBox { Header = "Host", Text = saved?.Host ?? core.RemoteHost, PlaceholderText = "music.example.net" };
            var password = new PasswordBox { Header = "Password", Password = saved?.Password ?? "" };
            var ports = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 12 };
            var metadata = new TextBox { Header = "Metadata port", Text = (saved?.MetadataPort ?? 7905).ToString(), Width = 136 };
            var audio = new TextBox { Header = "Audio port", Text = (saved?.AudioPort ?? 7906).ToString(), Width = 136 };
            ports.Children.Add(metadata);
            ports.Children.Add(audio);
            var tls = new CheckBox { Content = "Use TLS", IsChecked = saved?.Tls ?? false };
            var local = new CheckBox { Content = "Connect to local server / daemon", IsChecked = saved?.ConnectLocal ?? false };
            var playback = new ComboBox { Header = "Playback mode", SelectedIndex = -1 };
            playback.Items.Add("Streaming audio");
            playback.Items.Add("Control playback on the server");
            playback.SelectedIndex = saved?.ControlPlaybackOnServer == true ? 1 : 0;
            var certificate = new CheckBox { Content = "Allow an untrusted or expired audio certificate",
                IsEnabled = saved?.Tls ?? false, IsChecked = saved is { Tls: true, AllowUntrustedCertificate: true } };
            tls.Checked += (_, _) => certificate.IsEnabled = true;
            tls.Unchecked += (_, _) => { certificate.IsChecked = false; certificate.IsEnabled = false; };
            void ResetSavedAuthentication()
            {
                if (saved is null ||
                    (string.Equals(host.Text.Trim(), saved.Host, StringComparison.OrdinalIgnoreCase) &&
                     ushort.TryParse(metadata.Text, out var meta) && meta == saved.MetadataPort &&
                     ushort.TryParse(audio.Text, out var http) && http == saved.AudioPort &&
                     tls.IsChecked == saved.Tls))
                {
                    return;
                }
                if (password.Password == saved.Password)
                {
                    password.Password = "";
                }
                certificate.IsChecked = false;
            }
            host.TextChanged += (_, _) => ResetSavedAuthentication();
            metadata.TextChanged += (_, _) => ResetSavedAuthentication();
            audio.TextChanged += (_, _) => ResetSavedAuthentication();
            tls.Checked += (_, _) => ResetSavedAuthentication();
            tls.Unchecked += (_, _) => ResetSavedAuthentication();

            var endpoint = new StackPanel { Spacing = 12 };
            foreach (var control in new UIElement[] { host, password, ports, tls, certificate })
            {
                endpoint.Children.Add(control);
            }
            void UpdateEndpointVisibility() =>
                endpoint.Visibility = local.IsChecked == true ? Visibility.Collapsed : Visibility.Visible;
            local.Checked += (_, _) => UpdateEndpointVisibility();
            local.Unchecked += (_, _) => UpdateEndpointVisibility();
            UpdateEndpointVisibility();
            var panel = new StackPanel { Spacing = 12 };
            panel.Children.Add(local);
            panel.Children.Add(endpoint);
            panel.Children.Add(playback);

            if (await Dialog("Connect to a library", panel, "Connect") != ContentDialogResult.Primary)
            {
                return;
            }
            ushort.TryParse(metadata.Text, out var metadataPort);
            ushort.TryParse(audio.Text, out var audioPort);
            if (local.IsChecked != true && (host.Text.Trim().Length == 0 || metadataPort == 0 || audioPort == 0))
            {
                Report("Enter a host and valid port numbers.");
                return;
            }
            await ConnectRemote(new ServerSettings(host.Text.Trim(), password.Password, metadataPort, audioPort,
                tls.IsChecked == true, certificate.IsChecked == true, local.IsChecked == true,
                playback.SelectedIndex == 1), remember: true);
        });
    }

    private async Task ConnectRemote(ServerSettings settings, bool remember)
    {
        if (connectingRemote || core is not { } runtime)
        {
            return;
        }
        connectingRemote = true;
        try
        {
            Report(settings.ConnectLocal ? "Connecting to the local server…" : $"Connecting to {settings.Host}…",
                InfoBarSeverity.Informational);
            requestRevision++;
            await runtime.Connect(settings);
            UpdateRemoteMode(settings);
            Exception? saveError = null;
            if (remember)
            {
                try
                {
                    await settings.Save();
                }
                catch (Exception error)
                {
                    saveError = error;
                }
            }
            await ShowSelectedLibrary();
            if (saveError is not null)
            {
                Report("Connected, but Windows couldn't save the server settings.");
            }
        }
        finally
        {
            connectingRemote = false;
        }
    }

    private async void CreatePlaylist(object sender, RoutedEventArgs args)
    {
        if (core is null)
        {
            return;
        }
        await Run(async () =>
        {
            var name = new TextBox { Header = "Name", PlaceholderText = "Playlist name" };
            if (await Dialog("New playlist", name, "Create") == ContentDialogResult.Primary && name.Text.Trim().Length > 0)
            {
                var title = name.Text.Trim();
                await core.CreatePlaylist(title);
                await ReloadPlaylists(refreshTracks: false);
                Report($"Created {title}. Drag a track onto it to add it.", InfoBarSeverity.Success);
                playlistNoticeTimer.Start();
            }
        });
    }

    private void PlaylistContextMenu(UIElement sender, ContextRequestedEventArgs args)
    {
        var row = DropContainer(args.OriginalSource);
        if (row is null && !args.TryGetPosition(PlaylistList, out _))
        {
            row = PlaylistList.ContainerFromItem(PlaylistList.SelectedItem) as ListViewItem;
        }
        if (row?.Content is not LibraryEntry target)
        {
            return;
        }
        var rename = new MenuFlyoutItem { Text = "Rename playlist" };
        rename.Click += async (_, _) => await Run(() => RenamePlaylist(target));
        var delete = new MenuFlyoutItem { Text = "Delete playlist" };
        delete.Click += async (_, _) => await Run(() => DeletePlaylist(target));
        var menu = new MenuFlyout();
        if (target.Kind == PlaylistKind.Smart && NewSmartPlaylist.IsEnabled)
        {
            var edit = new MenuFlyoutItem { Text = "Edit smart playlist…" };
            edit.Click += async (_, _) => await Run(() => EditSmartPlaylist(target));
            menu.Items.Add(edit);

            if (playlist?.Id == target.Id && shown is { } snapshot)
            {
                var copy = new MenuFlyoutItem { Text = "Save as regular playlist…" };
                copy.Click += async (_, _) => await Run(() => SaveFixedCopy(target, snapshot));
                menu.Items.Add(copy);
            }
            menu.Items.Add(new MenuFlyoutSeparator());
        }
        menu.Items.Add(rename);
        menu.Items.Add(delete);
        if (args.TryGetPosition(row, out var position))
        {
            menu.ShowAt(row, position);
        }
        else
        {
            menu.ShowAt(row);
        }
        args.Handled = true;
    }

    private async Task DeletePlaylist(LibraryEntry target)
    {
        if (await Dialog("Delete playlist?", $"Remove ?{target.Name}? from your library?", "Delete") == ContentDialogResult.Primary)
        {
            await core!.DeletePlaylist(target.Id);
            await ReloadPlaylists(refreshTracks: page == Page.Playlist && playlist?.Id == target.Id);
        }
    }

    private async Task RenamePlaylist(LibraryEntry target)
    {
        var name = new TextBox { Header = "Name", Text = target.Name };
        if (await Dialog("Rename playlist", name, "Save name") == ContentDialogResult.Primary &&
            name.Text.Trim() is { Length: > 0 } updated)
        {
            await core!.RenamePlaylist(target.Id, updated);
            await ReloadPlaylists();
        }
    }

    private void ShowTrackMenu(object sender, RightTappedRoutedEventArgs args)
    {
        if (DropRow<TrackRow>(args.OriginalSource) is not TrackRow { IsLoaded: true } row || shown is null || core is null)
        {
            return;
        }
        if (page != Page.Queue || !SelectedQueueRows().Contains(row.Index))
        {
            TrackList.SelectedIndex = row.Index;
        }
        var menu = new MenuFlyout();
        void Add(string title, Func<Task> action)
        {
            var item = new MenuFlyoutItem { Text = title };
            item.Click += async (_, _) =>
            {
                if (row.Result == shown)
                {
                    await Run(action);
                }
            };
            menu.Items.Add(item);
        }
        var single = page != Page.Queue || SelectedQueueRows().Length == 1;
        if (single && !row.Track.Unavailable)
        {
            Add("Play", () => { PlayRow(row); return Task.CompletedTask; });
            if (page != Page.Queue)
            {
                Add("Play next", () => { core.Enqueue(row.Result, row.Index, TrackAction.Next); return Task.CompletedTask; });
                Add("Add to play queue", () => { core.Enqueue(row.Result, row.Index, TrackAction.Append); return Task.CompletedTask; });
            }
            if (row.Track.InSelectedLibrary)
            {
                Add("Add to playlist", () => ChoosePlaylist(row.Result, row.Index));
            }
        }
        if (page == Page.Queue)
        {
            Add("Remove from play queue", () => { RemoveQueueSelection(); return Task.CompletedTask; });
        }
        if (page == Page.Playlist && playlist is { Kind: PlaylistKind.Manual })
        {
            var id = playlist.Id;
            var ids = shown.GetIds();
            var index = row.Track.Row;
            Add("Remove from playlist", async () =>
            {
                await core.ReplacePlaylistTracks(id, ids.Where((_, position) => position != index).ToArray());
                await RefreshTracks();
            });
            void Move(string title, int delta) => Add(title, async () =>
            {
                var copy = (long[])ids.Clone();
                (copy[index], copy[index + delta]) = (copy[index + delta], copy[index]);
                await core.ReplacePlaylistTracks(id, copy);
                await RefreshTracks();
            });
            if (index > 0)
            {
                Move("Move up", -1);
            }
            if (index + 1 < ids.Length)
            {
                Move("Move down", 1);
            }
        }
        menu.ShowAt(TrackList, args.GetPosition(TrackList));
        args.Handled = true;
    }

    private async void EqualizerDialog(object sender, RoutedEventArgs args)
    {
        if (core is not { } runtime)
        {
            return;
        }
        await Run(async () =>
        {
            var state = runtime.Equalizer();
            var enabled = new ToggleSwitch { OnContent = "Enabled", OffContent = "Disabled", IsOn = state.Enabled };
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(enabled, "Equalizer enabled");
            var presets = new ComboBox
            {
                ItemsSource = new[] { "Custom", "Flat", "Warm", "Bright" }, SelectedIndex = 0,
                MinWidth = 104, VerticalAlignment = VerticalAlignment.Center
            };
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(presets, "Preset");

            var body = new StackPanel { Spacing = 8 };
            var header = new Grid { ColumnSpacing = 12 };
            header.ColumnDefinitions.Add(new ColumnDefinition());
            header.ColumnDefinitions.Add(new ColumnDefinition { Width = GridLength.Auto });
            Grid.SetColumn(presets, 1);
            header.Children.Add(enabled);
            header.Children.Add(presets);
            body.Children.Add(header);

            const int columns = 9;
            var sliders = new List<Slider>(state.Bands.Count);
            foreach (var bank in state.Bands.Chunk(columns))
            {
                var bands = new Grid { ColumnSpacing = 3 };
                foreach (var band in bank)
                {
                    string label = band.Frequency >= 1000 ? $"{band.Frequency / 1000d:0.#}k" : $"{band.Frequency}";
                    var column = new StackPanel { Spacing = 2 };
                    Grid.SetColumn(column, bands.ColumnDefinitions.Count);
                    bands.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(1, GridUnitType.Star) });
                    var gain = new Slider
                    {
                        Minimum = -20, Maximum = 20, Value = band.Gain, StepFrequency = 0.5, Height = 80,
                        Orientation = Orientation.Vertical, HorizontalAlignment = HorizontalAlignment.Center
                    };
                    Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(gain, $"{band.Frequency} Hz");
                    column.Children.Add(gain);
                    column.Children.Add(new TextBlock { Text = label, HorizontalAlignment = HorizontalAlignment.Center, FontSize = 11 });
                    bands.Children.Add(column);
                    sliders.Add(gain);
                }
                body.Children.Add(bands);
            }

            bool applyingPreset = false;
            void UpdateGains() => Try(() => runtime.SetEqualizerGains(sliders.Select(slider => slider.Value).ToArray()));
            enabled.Toggled += (_, _) => Try(() =>
            {
                runtime.SetEqualizerEnabled(enabled.IsOn);
                SetToolActive(EqualizerButton, "Equalizer", enabled.IsOn);
            });
            foreach (var slider in sliders)
            {
                slider.ValueChanged += (_, _) =>
                {
                    if (!applyingPreset)
                    {
                        presets.SelectedIndex = 0;
                        UpdateGains();
                    }
                };
            }
            presets.SelectionChanged += (_, _) =>
            {
                if (presets.SelectedIndex <= 0)
                {
                    return;
                }
                applyingPreset = true;
                for (int i = 0; i < sliders.Count; i++)
                {
                    sliders[i].Value = presets.SelectedIndex switch
                    {
                        2 => i < 5 ? 4 : i < 10 ? 1 : -2,
                        3 => i < 8 ? -2 : i < 13 ? 1 : 4,
                        _ => 0
                    };
                }
                applyingPreset = false;
                UpdateGains();
            };
            await Dialog("Equalizer", body);
        });
    }

    private async void SettingsDialog(object sender, RoutedEventArgs args)
    {
        if (core is null)
        {
            return;
        }
        await Run(async () =>
        {
            var output = core.Output();
            var panel = new StackPanel { Spacing = 12 };
            var driver = new ComboBox { Header = "Output driver (applies immediately)", ItemsSource = output.Drivers, SelectedItem = output.Driver, MinWidth = 300 };
            var devices = new ComboBox { Header = "Output device", MinWidth = 300 };
            var transport = new ComboBox { Header = "Transitions (applies immediately)", ItemsSource = new[] { "Gapless", "Crossfade" },
                SelectedIndex = (int)output.Transport, MinWidth = 300 };
            void SetDevices()
            {
                var configured = core.Output();
                OutputDevice[] options = [new("", "System default"), ..configured.Devices];
                devices.ItemsSource = options;
                devices.SelectedItem = options.FirstOrDefault(option => option.Id == configured.Device) ?? options[0];
            }
            SetDevices();
            driver.SelectionChanged += (_, _) => Try(() =>
            {
                if (driver.SelectedItem is string selected)
                {
                    core.SelectDriver(selected);
                    SetDevices();
                    core.ReloadOutput();
                }
            });
            panel.Children.Add(driver);
            panel.Children.Add(devices);
            transport.SelectionChanged += (_, _) => Try(() =>
            {
                if (transport.SelectedIndex >= 0)
                {
                    core.SelectTransport((OutputTransport)transport.SelectedIndex);
                    core.ReloadOutput();
                }
            });
            panel.Children.Add(transport);
            var outputStatus = new TextBlock { TextWrapping = TextWrapping.Wrap };
            var applyOutput = new Button { Content = "Apply output device" };
            applyOutput.Click += (_, _) =>
            {
                if (driver.SelectedItem is not string name || devices.SelectedItem is not OutputDevice device)
                {
                    return;
                }
                try
                {
                    core.SelectDevice(name, device.Id);
                    core.ReloadOutput();
                    outputStatus.Text = "Output device applied.";
                }
                catch (Exception error)
                {
                    outputStatus.Text = error.Message;
                }
            };
            panel.Children.Add(applyOutput);
            panel.Children.Add(outputStatus);

            var pluginPicker = new ComboBox
            {
                Header = "Installed plugin",
                ItemsSource = core.Plugins(),
                HorizontalAlignment = HorizontalAlignment.Stretch
            };
            var settingsHost = new ContentControl { HorizontalContentAlignment = HorizontalAlignment.Stretch };
            pluginPicker.SelectionChanged += (_, _) =>
            {
                if (pluginPicker.SelectedItem is Plugin selected)
                {
                    var current = core.Plugins().FirstOrDefault(item => item.Filename == selected.Filename) ?? selected;
                    try
                    {
                        settingsHost.Content = BuildPluginSettings(current);
                    }
                    catch (Exception error)
                    {
                        settingsHost.Content = new TextBlock { Text = error.Message, TextWrapping = TextWrapping.Wrap };
                    }
                }
            };
            pluginPicker.SelectedIndex = 0;
            var pluginPanel = new StackPanel { Spacing = 9 };
            pluginPanel.Children.Add(pluginPicker);
            pluginPanel.Children.Add(settingsHost);

            var tabs = new Pivot { MinWidth = 330 };
            tabs.Items.Add(new PivotItem { Header = "Output", Content = panel });
            tabs.Items.Add(new PivotItem { Header = "Plugins", Content = pluginPanel });
            if (!core.IsRemote)
            {
                tabs.Items.Add(new PivotItem { Header = "Music folders", Content = BuildIndexerPanel(core) });
            }
            await Dialog("Settings", tabs);
        });
    }

    private UIElement BuildPluginSettings(Plugin plugin)
    {
        var panel = new StackPanel { Spacing = 9 };
        var enabled = new ToggleSwitch { Header = "Enabled", IsOn = plugin.Enabled };
        panel.Children.Add(enabled);
        var entries = new List<(PluginSetting Setting, Func<SettingValue> Read)>();
        foreach (var setting in plugin.Id.Length == 0 ? Array.Empty<PluginSetting>() : core!.Settings(plugin.Id))
        {
            var label = setting.Key.Replace('_', ' ');
            switch (setting.Value)
            {
                case SettingValue.Boolean flag:
                {
                    var toggle = new ToggleSwitch { Header = label, IsOn = flag.Value };
                    panel.Children.Add(toggle);
                    entries.Add((setting, () => new SettingValue.Boolean(toggle.IsOn)));
                    break;
                }
                case SettingValue.Integer:
                case SettingValue.Number:
                {
                    var initial = setting.Value is SettingValue.Integer integer
                        ? integer.Value : ((SettingValue.Number)setting.Value).Value;
                    var number = new NumberBox
                    {
                        Header = label, Minimum = setting.Minimum, Maximum = setting.Maximum,
                        Value = initial, SmallChange = Math.Pow(10, -setting.Precision),
                        SpinButtonPlacementMode = NumberBoxSpinButtonPlacementMode.Compact
                    };
                    panel.Children.Add(number);
                    entries.Add((setting, () => setting.Value is SettingValue.Integer
                        ? new SettingValue.Integer(Convert.ToInt32(number.Value))
                        : new SettingValue.Number(number.Value)));
                    break;
                }
                case SettingValue.Text textValue:
                {
                    if (setting.Choices.Count != 0)
                    {
                        var choice = new ComboBox { Header = label, ItemsSource = setting.Choices, SelectedItem = textValue.Value };
                        panel.Children.Add(choice);
                        entries.Add((setting, () => new SettingValue.Text(choice.SelectedItem as string ?? textValue.Value)));
                    }
                    else
                    {
                        var text = new TextBox { Header = label, Text = textValue.Value };
                        panel.Children.Add(text);
                        entries.Add((setting, () => new SettingValue.Text(text.Text)));
                    }
                    break;
                }
            }
        }
        if (entries.Count == 0)
        {
            panel.Children.Add(new TextBlock { Text = "This plugin exposes no settings schema.", TextWrapping = TextWrapping.Wrap });
        }
        var applied = entries.ToDictionary(entry => entry.Setting.Key, entry => entry.Setting.Value);
        var scroll = new ScrollViewer { Content = panel, MaxHeight = 300, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled };
        var apply = new Button { Content = "Apply plugin settings" };
        var status = new TextBlock { TextWrapping = TextWrapping.Wrap };
        apply.Click += (_, _) =>
        {
            try
            {
                foreach (var entry in entries)
                {
                    var value = entry.Read();
                    if (!entry.Setting.AllowEmpty && value is SettingValue.Text { Value.Length: 0 })
                    {
                        throw new InvalidOperationException($"{entry.Setting.Key} requires a value.");
                    }
                    if (!Equals(value, applied[entry.Setting.Key]))
                    {
                        core!.WriteSetting(plugin.Id, entry.Setting.Key, value);
                        applied[entry.Setting.Key] = value;
                    }
                }
                if (enabled.IsOn != plugin.Enabled)
                {
                    core!.EnablePlugin(plugin.Filename, enabled.IsOn);
                    plugin = plugin with { Enabled = enabled.IsOn };
                    status.Text = "Settings applied. Plugin availability changes take effect after restart.";
                }
                else
                {
                    status.Text = "Plugin settings applied.";
                }
            }
            catch (Exception error)
            {
                status.Text = error.Message;
            }
        };
        var body = new StackPanel { Spacing = 8 };
        body.Children.Add(scroll);
        body.Children.Add(apply);
        body.Children.Add(status);
        return body;
    }
}
