import table

options = table.Options(mode="csv", header=True)
with table.Table.parse_file("docs/examples/input.csv", options) as parsed:
    print("abi_version:", table.abi_version())
    print("rows:", parsed.row_count, "columns:", parsed.column_count)
    print("column[2]:", parsed.column_text(2))
    print("cell[0][2]:", parsed.cell_text(0, 2))
    print("cell[1][2]:", parsed.cell_text(1, 2) or "<empty>")
    print("canonical:", parsed.canonical_bytes())
