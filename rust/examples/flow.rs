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

enum Search<'a> {
    Window(&'a str),
    Pick { query: &'a str, rank: i32 },
    Replay(&'a str),
}

fn search_demo(
    mut g: Graph,
    action: Search<'_>,
    source: Option<&str>,
    recording: Option<&str>,
) -> Result<(), Box<dyn std::error::Error>> {
    let model = if let Some(file) = source {
        if std::fs::metadata(file)?.len() > i32::MAX as u64 {
            return Err("list file too large".into());
        }
        g.model_lines("file", &std::fs::read(file)?)?
    } else {
        let labels: Vec<_> = (1..=100_000)
            .map(|key| {
                let color = if key % 2 == 1 { "蓝色" } else { "绿色" };
                format!("{color} #{key}")
            })
            .collect();
        let rows: Vec<_> = labels
            .iter()
            .enumerate()
            .map(|(i, s)| (i as u32 + 1, s.as_str()))
            .collect();
        g.model_source("data", &rows)?
    };
    let tape = if let Search::Replay(path) = action {
        if std::fs::metadata(path)?.len() > 64 * 1024 * 1024 {
            return Err("recording too large".into());
        }
        Some(std::fs::read(path)?)
    } else {
        None
    };
    // Old recordings need the previous numeric rows and wire order.
    let legacy = tape.as_ref().is_some_and(|bytes| {
        let header = bytes.split(|&b| b == b'\n').next().unwrap_or_default();
        let marker = br#"{"key":"matches","op":"map""#;
        header.windows(marker.len()).any(|w| w == marker)
    });
    let query = g.text_field("query", "输入关键词筛选", "")?;
    let (items, matches, chosen) = if legacy {
        g.label("matchesTitle", "匹配行数")?;
        let matches = g.number("matches", "匹配行数")?;
        g.label("chosenTitle", "已选键")?;
        let chosen = g.number("chosen", "已选键")?;
        (g.keyed_list("items", 32, 0)?, Some(matches), chosen)
    } else {
        let panel = g.search_panel("items")?;
        g.wire_model(model, panel.source, Policy::Batched)?;
        (panel.list, None, panel.selected)
    };
    let filter = g.model_filter("filter")?;
    let position = g.model_position("offset")?;
    let selected = g.last_index("selection", -1)?;
    g.wire_model(model, filter.items, Policy::Batched)?;
    g.wire_text_value(query.value, filter.query, Policy::Batched)?;
    g.wire_model(filter.out, items.items, Policy::Batched)?;
    g.wire_model(filter.out, position.items, Policy::Batched)?;
    g.wire_i64_event(items.scroll, position.scroll, Policy::Batched)?;
    g.wire_value(position.first, items.first, Policy::Batched)?;
    if let Some(matches) = matches {
        g.wire_value(position.count, matches, Policy::Batched)?;
    }
    g.wire_i64_event(items.activate, selected.input, Policy::Batched)?;
    g.wire_value(selected.value, chosen, Policy::Batched)?;
    if let Some(tape) = tape {
        g.replay(&tape)?;
        if source.is_none() {
            println!(
                "{} {} {}",
                g.model_size(filter.out)?,
                g.read(position.first)?,
                g.read(selected.value)?
            );
            println!("{}", g.inspect(true)?);
            print!("{}", g.svg()?);
        }
    } else {
        if recording.is_some() {
            g.record(true)?;
        }
        g.update(480, 640)?;
        g.route(Input::Tab, 0., 0., false, false)?;
        if let Search::Pick { query, rank } = action {
            if !query.is_empty() && !g.edit_text(TextEdit::Insert(query))? {
                return Err("query was not accepted".into());
            }
            g.update(480, 640)?;
            if rank as usize <= g.model_size(filter.out)? {
                if rank > 1 {
                    g.scroll(60., 176., rank - 1)?;
                    g.update(480, 640)?;
                }
                g.route(Input::ArrowDown, 0., 0., false, false)?;
                g.route(Input::Enter, 0., 0., false, false)?;
                g.update(480, 640)?;
                let (expected, _) = g.model_item(filter.out, (rank - 1) as usize)?;
                if g.read(selected.value)? != i64::from(expected) {
                    return Err("could not select requested result".into());
                }
            }
        } else if let Search::Window(font) = action {
            g.run("Tessel Flow Search", 480, 640, font)?;
        }
        if let Some(path) = recording {
            use std::io::Write;
            let tape = g.stop()?;
            std::fs::File::create_new(path)?.write_all(&tape)?;
        }
    }
    let key = g.read(selected.value)?;
    if source.is_some() && key > 0 {
        let (_, label) = g.model_item(model, (key - 1) as usize)?;
        println!("{key}\t{label}");
    }
    Ok(())
}

fn main() -> Result<(), Box<dyn std::error::Error>> {
    let mut g = Graph::new()?;
    let args: Vec<_> = std::env::args_os()
        .skip(1)
        .map(|s| s.into_string().map_err(|_| "expected UTF-8 arguments"))
        .collect::<Result<_, _>>()?;
    let (search_args, recording) = match args.as_slice() {
        [base @ .., flag, path]
            if flag == "--record"
                && (matches!(base, [op, _, _] if op == "--search")
                    || matches!(base, [op, _, _] | [op, _, _, _] if op == "--search-pick")) =>
        {
            (base, Some(path.as_str()))
        }
        all => (all, None),
    };
    match search_args {
        [op, font, rest @ ..] if op == "--search" && rest.len() <= 1 => {
            return search_demo(
                g,
                Search::Window(font),
                rest.first().map(String::as_str),
                recording,
            );
        }
        [op, path, rest @ ..] if op == "--search-replay" && rest.len() <= 1 => {
            return search_demo(
                g,
                Search::Replay(path),
                rest.first().map(String::as_str),
                None,
            );
        }
        [op, file, query, rest @ ..] if op == "--search-pick" && rest.len() <= 1 => {
            let rank = rest.first().map_or("1", String::as_str);
            if !rank.bytes().all(|b| b.is_ascii_digit()) {
                return Err("invalid result rank".into());
            }
            let rank = rank.parse::<i32>()?;
            if rank == 0 {
                return Err("invalid result rank".into());
            }
            return search_demo(g, Search::Pick { query, rank }, Some(file), recording);
        }
        _ => (),
    }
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
        _ => return Err("flow <font> | --replay file | --list <font> | --list-replay file | --text <font> | --text-record file | --text-replay file | --search <font> [lines.txt [--record tape]] | --search-pick lines.txt query [rank] [--record tape] | --search-replay tape [lines.txt]".into()),
    }
    Ok(())
}
