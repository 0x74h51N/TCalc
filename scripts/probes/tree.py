#
# TCalc - Copyright (C) 2025 Tahsin Önemli
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""A slot's widget tree on one line, with | at the cursor."""

from __future__ import annotations

from typing import assert_never

from probes.rows import Column, ExtraCell, Layer, ProbeError, Row, ValueType
from tcalc.debug import NodeInfo, SegInfo, SlotInfo, snapshot_slot
from tcalc.ui.widgets.math import ExpressionNode, ExpressionSlot

NODE_SUFFIX = "Widget"


def _node(node: NodeInfo[ExpressionNode]) -> str:
    slots = " ; ".join(_slot(slot) for slot in node.slots)
    return f"{node.cls_name.removesuffix(NODE_SUFFIX)}<{slots}>"


def _segment(seg: SegInfo) -> str:
    match seg.kind:
        case "edit":
            return repr(seg.shown_text())
        case "node":
            if seg.node is None:
                raise ProbeError("node segment has no node")
            return _node(seg.node)
        case "glyph":
            if seg.glyph_cls is None:
                raise ProbeError("glyph segment has no glyph class")
            return seg.glyph_cls
        case _:
            assert_never(seg.kind)


def _slot(slot: SlotInfo) -> str:
    return " ".join(_segment(seg) for seg in slot.segments)


def tree_row(text: str, layer: Layer, root: ExpressionSlot) -> Row:
    """The slot's tree as the row's value, and the text it serializes to beside it."""
    info = snapshot_slot(root)
    return Row(
        text, layer, ValueType.STR, _slot(info.root), (ExtraCell(Column.PLAIN, info.plain_text),)
    )
