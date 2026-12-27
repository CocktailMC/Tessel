use cocktail_tessel::{Align, Rect, run};

fn main() -> Result<(), String> {
    let font = std::env::args().nth(1).ok_or("counter <font.ttf>")?;
    let once = std::env::args().nth(2).as_deref() == Some("--once");
    let mut count = 0;
    run("Cocktail Tessel", 480, 340, &font, |f| {
        let w = f.width() as f32 - 64.;
        f.fill_rounded(Rect(32., 130., w, 80.), 0xe4eee9, 12.);
        f.text(
            Rect(32., 26., w, 30.),
            "COCKTAIL   /   TESSEL",
            16,
            0x11665f,
            Align::Left,
        );
        f.text(
            Rect(32., 69., w, 54.),
            "点击计数器",
            32,
            0x142e31,
            Align::Left,
        );
        if f.button(1, Rect(32., 218., w, 50.), "点击  +1") {
            count += 1;
        }
        f.text(
            Rect(44., 130., w - 24., 80.),
            &count.to_string(),
            52,
            0x142e31,
            Align::Left,
        );
        f.text(
            Rect(32., 288., w, 30.),
            f.backend(),
            14,
            0x486964,
            Align::Left,
        );
        if once {
            println!("{}", f.backend());
            f.quit();
        }
    })
}
