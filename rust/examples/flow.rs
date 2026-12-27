use cocktail_tessel::graph::{Graph, Policy};
fn main() -> Result<(), Box<dyn std::error::Error>> {
    let mut g = Graph::new()?;
    let a = g.panel("left", "计数器 A", 0)?;
    let b = g.panel("right", "计数器 B", 10)?;
    let reset = g.button("reset", "全部重置")?;
    g.wire_event(reset, a.reset, Policy::Batched)?;
    g.wire_event(reset, b.reset, Policy::Batched)?;
    let args: Vec<_> = std::env::args().skip(1).collect();
    match args.as_slice() {
        [font] => g.run("Tessel Panels", 420, 440, font)?,
        [op, file] if op == "--replay" => {
            g.replay(&std::fs::read(file)?)?;
            println!("{} {}", g.read(a.value)?, g.read(b.value)?);
            println!("{}", g.inspect(true)?);
            print!("{}", g.svg()?);
        }
        _ => return Err("flow <font> | --replay file".into()),
    }
    Ok(())
}
