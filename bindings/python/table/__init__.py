"""Python interface to the stable table C ABI."""

from dataclasses import asdict, dataclass, field

from . import _table as _native
from ._table import SourceTree as _SourceTree
from ._table import Table as _Table
from ._table import (
    TableError,
    abi_version,
)


@dataclass
class Limits:
    max_input_bytes: int = 0
    max_records: int = 0
    max_data_rows: int = 0
    max_fields_per_record: int = 0
    max_total_fields: int = 0
    max_columns: int = 0
    max_header_bytes: int = 0
    max_cell_bytes: int = 0
    max_total_cell_bytes: int = 0
    max_retained_source_bytes: int = 0
    max_syntax_metadata_units: int = 0
    max_diagnostics: int = 0
    max_diagnostic_bytes: int = 0
    max_canonical_output_bytes: int = 0


@dataclass
class Options:
    mode: str = "csv"
    header: bool = False
    ragged: str = "error"
    limits: Limits = field(default_factory=Limits)

    def as_dict(self):
        limits = asdict(self.limits) if isinstance(self.limits, Limits) else dict(self.limits)
        return {"mode": self.mode, "header": self.header, "ragged": self.ragged,
                "limits": limits}


def _options(value):
    if value is None:
        return None
    if isinstance(value, Options):
        return value.as_dict()
    if isinstance(value, dict):
        result = dict(value)
        limits = result.get("limits")
        if isinstance(limits, Limits):
            result["limits"] = asdict(limits)
        return result
    raise TypeError("options must be an Options instance or dict")


class Table(_Table):
    @classmethod
    def parse(cls, data: bytes, options: Options | None = None):
        return super().parse(data, _options(options))

    @classmethod
    def parse_file(cls, path: str, options: Options | None = None):
        return super().parse_file(path, _options(options))

    def cell_text(self, row: int, column: int) -> str | None:
        value = self.cell(row, column)
        return None if value is None else self.decode_text(value)

    def column_text(self, column: int) -> str | None:
        value = self.column(column)
        return None if value is None else self.decode_text(value)

    def column_index_text(self, name: str) -> int | None:
        return self.column_index(name.encode("utf-8"))

    def marshal(self, options=None):
        return super().marshal(_options(options))


class SourceTree(_SourceTree):
    @classmethod
    def parse(cls, data: bytes, options: Options | None = None):
        return super().parse(data, _options(options))

    @classmethod
    def parse_file(cls, path: str, options: Options | None = None):
        return super().parse_file(path, _options(options))


STATUS_NAMES = {
    getattr(_native, name): name
    for name in dir(_native)
    if name.startswith("TABLE_ABI_STATUS_")
}
CATEGORY_NAMES = {
    getattr(_native, name): name
    for name in dir(_native)
    if name.startswith("TABLE_ABI_CATEGORY_")
}
STATUS_EXCEPTION_MAPPING = {
    "TABLE_ABI_STATUS_OK": None,
    "TABLE_ABI_STATUS_INVALID_ARGUMENT": TableError,
    "TABLE_ABI_STATUS_ERROR": TableError,
    "TABLE_ABI_STATUS_NO_MEMORY": TableError,
    "TABLE_ABI_STATUS_IO_FAILURE": TableError,
    "TABLE_ABI_STATUS_EOF": None,
}
CATEGORY_EXCEPTION_MAPPING = {
    name: TableError for name in (
        "TABLE_ABI_CATEGORY_NONE", "TABLE_ABI_CATEGORY_INVALID_UTF8",
        "TABLE_ABI_CATEGORY_INVALID_MODE", "TABLE_ABI_CATEGORY_UNEXPECTED_TOKEN",
        "TABLE_ABI_CATEGORY_INVALID_QUOTE",
        "TABLE_ABI_CATEGORY_UNTERMINATED_QUOTED_FIELD",
        "TABLE_ABI_CATEGORY_INVALID_CONTROL", "TABLE_ABI_CATEGORY_INVALID_RECORD",
        "TABLE_ABI_CATEGORY_INVALID_HEADER", "TABLE_ABI_CATEGORY_DUPLICATE_COLUMN",
        "TABLE_ABI_CATEGORY_INVALID_ROW_WIDTH", "TABLE_ABI_CATEGORY_RESOURCE_LIMIT",
        "TABLE_ABI_CATEGORY_UNSUPPORTED_REPRESENTATION",
        "TABLE_ABI_CATEGORY_IO_FAILURE", "TABLE_ABI_CATEGORY_OUTPUT_FAILURE",
    )
}

__all__ = [
    "CATEGORY_EXCEPTION_MAPPING",
    "CATEGORY_NAMES",
    "STATUS_EXCEPTION_MAPPING",
    "STATUS_NAMES",
    "Limits",
    "Options",
    "SourceTree",
    "Table",
    "TableError",
    "abi_version",
]
