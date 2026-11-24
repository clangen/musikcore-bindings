use eframe::egui;

/* the same image is used for the native icon and the in-app logo. */
const PNG: &[u8] = include_bytes!("../assets/musikcube.png");

pub fn window_icon() -> egui::IconData {
    let image = image::load_from_memory(PNG)
        .expect("the embedded musikcube icon must be a valid PNG")
        .into_rgba8();
    #[cfg(target_os = "macos")]
    let image = {
        /* Dock icons need transparent space around the artwork to match the
        size of other applications. eframe applies this icon to the Dock. */
        let margin = image.width() / 16;
        let mut padded =
            image::RgbaImage::new(image.width() + margin * 2, image.height() + margin * 2);
        image::imageops::overlay(&mut padded, &image, margin.into(), margin.into());
        padded
    };
    egui::IconData {
        width: image.width(),
        height: image.height(),
        rgba: image.into_raw(),
    }
}

pub fn texture(context: &egui::Context) -> egui::TextureHandle {
    let icon = image::load_from_memory(PNG)
        .expect("the embedded musikcube icon must be a valid PNG")
        .into_rgba8();
    let image = egui::ColorImage::from_rgba_unmultiplied(
        [icon.width() as usize, icon.height() as usize],
        icon.as_raw(),
    );
    context.load_texture("musikcube-logo", image, egui::TextureOptions::LINEAR)
}
