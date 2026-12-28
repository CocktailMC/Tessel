use cocktail_tessel::graph::{Graph, Input, Policy, TextEdit};

fn text_demo(mut g: Graph, op: &str, path: &str) -> Result<(), Box<dyn std::error::Error>> {
    let field = g.text_field("query", "输入文字，按回车提交", "")?;
    let length = g.text_length("length")?;
    let inserts = g.count_text("inserts")?;
    let last = g.last_text("last")?;
    let submits = g.counter("submits", 0)?;
    g.wire_text_value(field.value, length.input, Policy::Batched)?;
    g.wire_text_event(field.inserted, inserts.input, Policy::Batched)?;
    g.wire_text_event(field.inserted, last.input, Policy::Batched)?;
    g.wire_event(field.submit, submits.inc, Policy::Batched)?;
    for (key, title, source) in [
        ("size", "字符数", length.out),
        ("fragments", "插入次数", inserts.value),
        ("sent", "提交次数", submits.value),
    ] {
        g.label(&format!("{key}Title"), title)?;
        let number = g.number(key, title)?;
        g.wire_value(source, number, Policy::Batched)?;
    }
    if op == "--text" {
        g.update(420, 460)?;
        g.route(Input::Tab, 0., 0., false, false)?;
        g.run("Tessel Text", 420, 460, path)?;
    } else if op == "--text-record" {
        use TextEdit::*;
        fn frame(g: &mut Graph) -> cocktail_tessel::graph::Result<()> {
            g.update(420, 460)?;
            println!("{}", g.inspect(true)?);
            Ok(())
        }
        g.record(true)?;
        frame(&mut g)?;
        g.route(Input::Tab, 0., 0., false, false)?;
        g.edit_text(Compose {
            text: "lan",
            start: 1,
            length: 2,
        })?;
        g.route(Input::Enter, 0., 0., false, false)?;
        frame(&mut g)?;
        g.edit_text(Insert("蓝"))?;
        g.edit_text(Insert("蓝"))?;
        frame(&mut g)?;
        g.edit_text(Insert("🍵A"))?;
        frame(&mut g)?;
        g.edit_text(Place {
            offset: 1,
            extend: false,
        })?;
        g.edit_text(Place {
            offset: 3,
            extend: true,
        })?;
        frame(&mut g)?;
        g.edit_text(Compose {
            text: "lv",
            start: 2,
            length: 0,
        })?;
        frame(&mut g)?;
        g.route(Input::Cancel, 0., 0., false, false)?;
        g.edit_text(Insert("绿"))?;
        g.route(Input::Enter, 0., 0., false, false)?;
        g.route(Input::Enter, 0., 0., false, true)?;
        frame(&mut g)?;
        g.edit_text(Home { extend: false })?;
        g.edit_text(DeleteForward)?;
        g.edit_text(End { extend: false })?;
        g.edit_text(Backspace)?;
        frame(&mut g)?;
        g.edit_text(SelectAll)?;
        g.edit_text(Insert("<&"))?;
        frame(&mut g)?;
        g.edit_text(Left { extend: true })?;
        frame(&mut g)?;
        g.edit_text(Right { extend: false })?;
        g.route(Input::Blur, 0., 0., false, false)?;
        assert!(!g.edit_text(Insert("ignored"))?);
        frame(&mut g)?;
        std::fs::write(path, g.stop()?)?;
    } else {
        g.replay(&std::fs::read(path)?)?;
        println!("{}", g.read_text(field.value)?);
        println!("{}", g.read_text(last.value)?);
        println!(
            "{} {} {}",
            g.read(length.out)?,
            g.read(inserts.value)?,
            g.read(submits.value)?
        );
        println!("{}", g.inspect(true)?);
        print!("{}", g.svg()?);
    }
    Ok(())
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let mut g = Graph::new()?;
    let args: Vec<_> = std::env::args().skip(1).collect();
    if let [op, path] = args.as_slice() {
        if matches!(op.as_str(), "--text" | "--text-record" | "--text-replay") {
            return text_demo(g, op, path);
        }
    }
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
        _ => return Err("flow <font> | --replay file | --list <font> | --list-replay file | --text <font> | --text-record file | --text-replay file".into()),
    }
    Ok(())
}
