use cocktail_tessel::graph::{Graph, Policy};
fn main() -> Result<(), Box<dyn std::error::Error>> {
    let mut g = Graph::new()?;
    let args: Vec<_> = std::env::args().skip(1).collect();
    let (left, right) = if matches!(args.as_slice(), [op,_] if op == "--list" || op == "--list-replay")
    {
        let label = g.number("chosen", "选中索引")?;
        let list = g.indexed_list("items", "项目 ", 1_000_000, 32, 0)?;
        let first = g.scroll_position("offset", 1_000_000)?;
        let selected = g.last_index("selection", -1)?;
        g.wire_i64_event(list.scroll, first.input, Policy::Batched)?;
        g.wire_value(first.value, list.first, Policy::Batched)?;
        g.wire_i64_event(list.activate, selected.input, Policy::Batched)?;
        g.wire_value(selected.value, label, Policy::Batched)?;
        (first.value, selected.value)
    } else {
        let a = g.panel("left", "计数器 A", 0)?;
        let b = g.panel("right", "计数器 B", 10)?;
        let reset = g.button("reset", "全部重置")?;
        g.wire_event(reset, a.reset, Policy::Batched)?;
        g.wire_event(reset, b.reset, Policy::Batched)?;
        (a.value, b.value)
    };
    match args.as_slice() {
        [font] => g.run("Tessel Panels", 420, 440, font)?,
        [op, font] if op == "--list" => g.run("Tessel List", 420, 540, font)?,
        [op, file] if op == "--replay" || op == "--list-replay" => {
            g.replay(&std::fs::read(file)?)?;
            println!("{} {}", g.read(left)?, g.read(right)?);
            println!("{}", g.inspect(true)?);
            print!("{}", g.svg()?);
        }
        _ => return Err("flow <font> | --replay file | --list <font> | --list-replay file".into()),
    }
    Ok(())
}
