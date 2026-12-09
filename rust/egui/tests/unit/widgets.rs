/* text already contained by its cell can share the table's GPU clip. */
use crate::widgets;
use eframe::egui::{self, Color32, FontId, Rect, pos2, vec2};
use std::time::Instant;

fn text_frame(ctx: &egui::Context) -> egui::FullOutput {
    let mut output = ctx.run_ui(
        egui::RawInput {
            screen_rect: Some(Rect::from_min_size(pos2(0.0, 0.0), vec2(1200.0, 800.0))),
            ..Default::default()
        },
        |ui| {
            for row in 0..20 {
                for column in 0..4 {
                    widgets::clipped_text_font(
                        ui.painter(),
                        Rect::from_min_size(
                            pos2(20.0 + column as f32 * 280.0, 20.0 + row as f32 * 30.0),
                            vec2(260.0, 30.0),
                        ),
                        "Cached track metadata",
                        Color32::WHITE,
                        FontId::proportional(13.0),
                        false,
                    );
                }
            }
        },
    );
    /* no GPU backend consumes atlas uploads in these headless tests. */
    output.textures_delta.clear();
    output
}

#[test]
fn contained_table_text_shares_a_single_draw_batch() {
    let ctx = egui::Context::default();
    let output = text_frame(&ctx);
    let primitives = ctx.tessellate(output.shapes, output.pixels_per_point);
    assert_eq!(primitives.len(), 1, "cell clips must not split contained text into separate draws");
}

#[test]
#[ignore = "manual Release rendering benchmark"]
fn table_render_benchmark() {
    let ctx = egui::Context::default();
    for _ in 0..20 {
        let output = text_frame(&ctx);
        std::hint::black_box(ctx.tessellate(output.shapes, output.pixels_per_point));
    }
    let start = Instant::now();
    let mut batches = 0;
    for _ in 0..2000 {
        let output = text_frame(&ctx);
        batches += ctx.tessellate(output.shapes, output.pixels_per_point).len();
    }
    eprintln!("2000 table frames: {:?}; {} draw batches/frame", start.elapsed(), batches / 2000);
}

#[test]
fn text_keeps_cell_clipping_when_glyphs_cross_an_edge() {
    let ctx = egui::Context::default();
    let cell = Rect::from_min_size(pos2(20.25, 20.25), vec2(50.0, 4.0));
    let mut output = ctx.run_ui(egui::RawInput::default(), |ui| {
        assert!(widgets::clipped_text_font(
            ui.painter(),
            cell,
            "A title much wider than the cell",
            Color32::WHITE,
            FontId::proportional(13.0),
            false,
        ));
    });
    output.textures_delta.clear();
    let text =
        output.shapes.iter().find(|shape| matches!(shape.shape, egui::Shape::Text(_))).unwrap();
    assert_eq!(text.clip_rect, cell);
}
