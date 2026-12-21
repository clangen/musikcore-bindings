using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Musikcore;

namespace Musikcube.WinUI;

public sealed partial class MainWindow
{
    private async void CreateSmartPlaylist(object sender, RoutedEventArgs args) =>
        await Run(() => EditSmartPlaylist(null));

    private async Task EditSmartPlaylist(LibraryEntry? target)
    {
        if (dialogActive || core is not { CanEditSmartPlaylists: true } runtime)
        {
            return;
        }

        // Pin the editor to the original library even when the main browser
        // receives a library refresh while the dialog is open.
        dialogActive = true;
        try
        {
            using var library = runtime.PlaylistContext.OpenSelectedLibrary();
            var editor = new SmartPlaylistEditor(runtime.PlaylistContext, library, target?.Id)
            {
                XamlRoot = Shell.XamlRoot
            };
            if (await editor.ShowEditorAsync() == ContentDialogResult.Primary && editor.SavedId is long id &&
                core == runtime && runtime.IsSelected(library))
            {
                await ReloadPlaylists(openId: id);
            }
        }
        finally
        {
            dialogActive = false;
        }
    }

    private async Task SaveFixedCopy(LibraryEntry target, TrackList snapshot)
    {
        var name = new TextBox { Header = "Name", Text = $"{target.Name} (copy)" };
        if (await Dialog("Save as regular playlist", name, "Save") != ContentDialogResult.Primary ||
            name.Text.Trim() is not { Length: > 0 } title || core is not { } runtime)
        {
            return;
        }

        // A refresh can retire the displayed snapshot while the prompt is
        // open. Never substitute a newly evaluated playlist for those rows.
        if (shown != snapshot || playlist?.Id != target.Id)
        {
            throw new InvalidOperationException("The displayed tracks changed. Review them before saving a copy.");
        }
        using var library = runtime.PlaylistContext.OpenSelectedLibrary();
        var id = await runtime.PlaylistContext.CreatePlaylistFromTracksAsync(title, snapshot, library);
        if (core == runtime && runtime.IsSelected(library))
        {
            await ReloadPlaylists(openId: id);
        }
    }
}
