use ratatui::{
    DefaultTerminal, Frame, Terminal, TerminalOptions, Viewport, backend::CrosstermBackend,
    buffer::Buffer, layout::Rect,
};
use std::io;

#[derive(Default)]
pub struct Screen {
    previous: Buffer,
}

impl Screen {
    pub fn draw(
        &mut self,
        terminal: &mut DefaultTerminal,
        area: Rect,
        draw: impl FnOnce(&mut Frame),
    ) -> io::Result<()> {
        if self.previous.area != area {
            // a fullscreen resize clears before drawing. seed a fixed viewport
            // with the surviving cells so the terminal receives a single diff.
            *terminal = Terminal::with_options(
                CrosstermBackend::new(io::stdout()),
                TerminalOptions {
                    viewport: Viewport::Fixed(area),
                },
            )?;
            let overlap = self.previous.area.intersection(area);
            let buffer = terminal.current_buffer_mut();
            for y in overlap.top()..overlap.bottom() {
                for x in overlap.left()..overlap.right() {
                    buffer[(x, y)] = self.previous[(x, y)].clone();
                }
            }
            terminal.swap_buffers();
        }
        self.previous.clone_from(terminal.draw(draw)?.buffer);
        Ok(())
    }
}
