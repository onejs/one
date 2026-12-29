// cargo run --locked --manifest-path packages/one-v3/native/windows/Cargo.toml
use std::{collections::BTreeMap, fs, path::Path, process::Command};
use windows_metadata::{
    MethodAttributes, Type, TypeName,
    reader::{File, Index},
};

const DATA: &str = "Windows.ApplicationModel.DataTransfer";
const PICKERS: &str = "Windows.Storage.Pickers";
const STORAGE: &str = "Windows.Storage";

// select overloads by parameter types. winmd supplies names, static dispatch and return types.
const CLASSES: &[(&str, &str, &[(&str, &[Type])])] = &[
    (
        DATA,
        "DataPackageView",
        &[("Contains", &[Type::String]), ("GetTextAsync", &[])],
    ),
    (
        STORAGE,
        "StorageFile",
        &[("get_Name", &[]), ("get_Path", &[])],
    ),
    (DATA, "Clipboard", &[("GetContent", &[])]),
    (DATA, "StandardDataFormats", &[("get_Text", &[])]),
    (
        PICKERS,
        "FileOpenPicker",
        &[
            (".ctor", &[]),
            ("get_FileTypeFilter", &[]),
            ("PickSingleFileAsync", &[]),
        ],
    ),
];

fn camel(name: &str) -> String {
    name[..1].to_ascii_lowercase() + &name[1..]
}

fn method<'a>(
    index: &'a Index,
    ns: &str,
    owner: &str,
    name: &str,
    args: &[Type],
    generics: &[Type],
) -> windows_metadata::reader::MethodDef<'a> {
    let mut matches = index.expect(ns, owner).methods().filter(|m| {
        m.name() == name
            && m.flags().contains(MethodAttributes::Public)
            && m.signature(generics).types == args
    });
    let found = matches
        .next()
        .unwrap_or_else(|| panic!("missing {ns}.{owner}.{name}"));
    assert!(matches.next().is_none());
    found
}

fn ts(ty: &Type) -> String {
    match ty {
        Type::Void => "void".into(),
        Type::Bool => "boolean".into(),
        Type::String => "string".into(),
        Type::ClassName(name) if name.generics.is_empty() => name.name.clone(),
        _ => panic!("missing Windows projection for {ty:?}"),
    }
}

fn main() {
    let index = Index::new(vec![File::new(windows_default::WINRT.to_vec()).unwrap()]);
    let root = Path::new(env!("CARGO_MANIFEST_DIR"));
    let repo = root.ancestors().nth(4).unwrap();
    let dest = repo.join("packages/one-v3/src/platform/sdk/windows");
    fs::create_dir_all(&dest).unwrap();
    let banner = "// generated from Windows.winmd by one-v3/native/windows\n";
    let mut cpp = String::from(banner);
    let mut modules = BTreeMap::new();
    let mut objects = BTreeMap::new();
    for &(ns, owner, methods) in CLASSES {
        let class = methods.iter().any(|(name, _)| *name == ".ctor");
        let mut members = Vec::new();
        let mut fields = Vec::new();
        let mut is_static = false;
        for &(name, args) in methods {
            let m = method(&index, ns, owner, name, args, &[]);
            let signature = m.signature(&[]);
            let statics = m.flags().contains(MethodAttributes::Static);
            let projection = format!("winrt::{}::{owner}", ns.replace('.', "::"));
            let op = format!("{ns}.{owner}.{}", name.trim_start_matches('.'));
            if name == ".ctor" {
                assert!(!statics && args.is_empty());
                members.push(format!("  #handle = __peachDesktop('{op}')"));
                cpp.push_str(&format!("if (op == \"{op}\") {{\n  {projection} picker;\n  check_hresult(picker.as<IInitializeWithWindow>()->Initialize(window));\n  return sdkValue(env, picker);\n}}\n"));
                continue;
            }
            is_static = statics;
            let receiver = if statics {
                format!("{projection}::")
            } else {
                format!("sdkReceiver<{projection}>(call).")
            };
            let handle = if statics {
                ""
            } else if class {
                ", this.#handle"
            } else {
                ", handle"
            };
            let getter = name.starts_with("get_");
            let native = name.strip_prefix("get_").unwrap_or(name);
            let js = camel(native);
            let result = &signature.return_type;
            let mut async_result = false;
            let mut nullable = false;
            let mut ty = result;
            if let Type::ClassName(TypeName {
                namespace,
                name,
                generics,
            }) = result
            {
                if namespace == "Windows.Foundation.Collections" && name == "IVector`1" {
                    let append = method(&index, namespace, "IVector", "Append", generics, generics);
                    assert_eq!(generics, &[Type::String]);
                    assert_eq!(append.signature(generics).return_type, Type::Void);
                    let param = append.params().next().unwrap();
                    let value = param.name();
                    let method = append.name();
                    members.push(format!("  readonly {js} = {{\n    {}: ({value}: string): void => __peachDesktop('{op}.{method}'{handle}, {value}),\n  }}",camel(method)));
                    cpp.push_str(&format!("if (op == \"{op}.{method}\") {{\n  {receiver}{native}().{method}(sdkString(call, 2));\n  return result;\n}}\n"));
                    continue;
                }
                if namespace == "Windows.Foundation" && name == "IAsyncOperation`1" {
                    async_result = true;
                    ty = &generics[0];
                    nullable = owner == "FileOpenPicker" && native == "PickSingleFileAsync";
                }
            }
            let mut params = vec![];
            let mut values = String::new();
            let mut native_args = vec![];
            for (i, param) in m.params().enumerate() {
                assert_eq!(args[i], Type::String);
                params.push(format!("{}: {}", param.name(), ts(&args[i])));
                values.push_str(&format!(", {}", param.name()));
                native_args.push(format!(
                    "sdkString(call, {})",
                    i + if statics { 1 } else { 2 }
                ));
            }
            assert_eq!(params.len(), args.len());
            let expression = format!("{receiver}{native}({})", native_args.join(", "));
            let convert = if async_result {
                "sdkPromise"
            } else {
                "sdkValue"
            };
            cpp.push_str(&format!(
                "if (op == \"{op}\")\n  return {convert}(env, {expression});\n"
            ));
            let returns = ts(ty) + if nullable { " | null" } else { "" };
            let returns = if async_result {
                format!("Promise<{returns}>")
            } else {
                returns
            };
            let declaration = if getter {
                format!("readonly {js}")
            } else {
                format!("{js}({})", params.join(", "))
            };
            fields.push(format!("  {declaration}: {returns}"));
            let prefix = if getter {
                "get "
            } else if async_result {
                "async "
            } else {
                ""
            };
            let call = format!("__peachDesktop('{op}'{handle}{values})");
            let body = if let Type::ClassName(t) = ty {
                let wrap = objects
                    .get(&(t.namespace.as_str(), t.name.as_str()))
                    .expect("declare return type first");
                let wait = if async_result { "await " } else { "" };
                let cancel = if nullable {
                    "\n    if (handle === null) return null"
                } else {
                    ""
                };
                format!("const handle = {wait}{call}{cancel}\n    return {{\n{wrap}\n    }}")
            } else {
                format!("return {call}")
            };
            members.push(format!(
                "  {prefix}{js}({}): {returns} {{\n    {body}\n  }}",
                params.join(", ")
            ));
        }
        let module = modules.entry(ns).or_insert_with(String::new);
        if class {
            module.push_str(&format!(
                "\nexport class {owner} {{\n{}\n}}\n",
                members.join("\n")
            ));
        } else if is_static {
            module.push_str(&format!(
                "\nexport const {owner} = {{\n{},\n}}\n",
                members.join(",\n")
            ));
        } else {
            let wrapped = members.join(",\n") + ",";
            objects.insert(
                (ns, owner),
                wrapped
                    .lines()
                    .map(|s| format!("    {s}"))
                    .collect::<Vec<_>>()
                    .join("\n"),
            );
            module.push_str(&format!(
                "\nexport interface {owner} {{\n{}\n}}\n",
                fields.join("\n")
            ));
        }
    }
    for (ns, body) in modules {
        let mut module = String::from(banner);
        if ns == PICKERS {
            module.push_str("import type { StorageFile } from './Windows.Storage'\n\n");
        }
        if body.contains("__peachDesktop") {
            module.push_str(
                "declare function __peachDesktop<T>(op: string, ...args: unknown[]): T\n",
            );
        }
        fs::write(dest.join(format!("{ns}.ts")), module + &body).unwrap();
    }
    fs::write(
        repo.join("packages/peach-engine/core-abi/windows/WindowsSDK.inc"),
        cpp,
    )
    .unwrap();
    assert!(
        Command::new("bun")
            .current_dir(repo)
            .args(["x", "--no-install", "oxfmt", "--write"])
            .arg(dest)
            .status()
            .unwrap()
            .success()
    );
}
