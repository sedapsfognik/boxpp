"""`BoxppEnums.js` (`<Name>Enums.js` with --protocol): every enum of a protocol as a frozen JS object, for QML.

    boxpp js-enums <enums dir> -o <file>

    var Currency = Object.freeze({ Invalid: 0, GBP: 1, EUR: 2, ... })

QML imports it as `import "qrc:/…/BoxppEnums.js" as BoxppEnums` and reads
`BoxppEnums.Currency.GBP`. No C++ registration (Q_ENUM_NS) is needed.
"""


import sys
from pathlib import Path
from typing import List, Tuple

from boxpp_codegen.common.errors import SpecError
from boxpp_codegen.common import layout
from boxpp_codegen.common.output import banner, write_file
from boxpp_codegen.spec.enums import parse_enum_yaml


def _parse_enum_spec(spec_path: Path) -> Tuple[str, str, List[Tuple[str, int]]]:
    """(name, description, [(key, value), ...]) sorted by value — read by the C++
    enum generator's parser, so both languages number the values the same way
    (a plain-string value takes its position)."""
    name, description, values, *_ = parse_enum_yaml(str(spec_path))
    return name or spec_path.stem, description, sorted(values, key=lambda kv: kv[1])


def generate(enums_dir: Path, output_file: Path) -> None:
    spec_files = sorted(enums_dir.glob("*.yaml"))
    if not spec_files:
        print(f"WARNING: No YAML enum specs found in {enums_dir}", file=sys.stderr)
        return

    lines: List[str] = []
    lines.append(banner("js-enums", f"{enums_dir.name}/*.yaml"))
    lines.append("//")
    js = layout.qml_name("Enums")
    lines.append(f"// Import in QML:    import \"qrc:/src/js/generated/{js}.js\" as {js}")
    lines.append(f"// Import in JS:     .import \"generated/{js}.js\" as {js}")
    lines.append(f"// Usage (enum):     {js}.MoneyType.RealMoney  /  {js}.Currency.UAH")
    lines.append(f"// Usage (helpers):  {js}.moneyTypeToString(1)  →  \"RealMoney\"  /  {js}.currencyStringToNumber(\"USD\")  →  3")
    lines.append(".pragma library")
    lines.append("")

    for spec_path in spec_files:
        enum_name, description, pairs = _parse_enum_spec(spec_path)

        if description:
            lines.append(f"/** {description} */")

        kv_parts = [f"{k}: {v}" for k, v in pairs]
        kv_str = ", ".join(kv_parts)
        lines.append(f"var {enum_name} = Object.freeze({{ {kv_str} }})")

        camel_name = enum_name[0].lower() + enum_name[1:]
        lines.append(f"function {camel_name}ToString(value) {{ return Object.keys({enum_name}).find(k => {enum_name}[k] === value) ?? \"Invalid\" }}")
        lines.append(f"function {camel_name}StringToNumber(str) {{ return {enum_name}[str] ?? -1 }}")
        lines.append("")

    write_file(output_file, "\n".join(lines) + "\n")
    print(f"Generated {output_file}")


def run(enums_dir: Path, out_file: Path) -> None:
    enums_dir = Path(enums_dir)
    if not enums_dir.is_dir():
        raise SpecError(f"enums spec folder not found: {enums_dir}")
    generate(enums_dir, Path(out_file))
