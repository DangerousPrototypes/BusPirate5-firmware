#!/usr/bin/env python3
"""Calculate TI-style DAC voltage-regulator margining networks."""

from __future__ import annotations

import argparse
import math
from dataclasses import dataclass
from pathlib import Path


E24 = (
    100,
    110,
    120,
    130,
    150,
    160,
    180,
    200,
    220,
    240,
    270,
    300,
    330,
    360,
    390,
    430,
    470,
    510,
    560,
    620,
    680,
    750,
    820,
    910,
)
E96 = (
    100,
    102,
    105,
    107,
    110,
    113,
    115,
    118,
    121,
    124,
    127,
    130,
    133,
    137,
    140,
    143,
    147,
    150,
    154,
    158,
    162,
    165,
    169,
    174,
    178,
    182,
    187,
    191,
    196,
    200,
    205,
    210,
    215,
    221,
    226,
    232,
    237,
    243,
    249,
    255,
    261,
    267,
    274,
    280,
    287,
    294,
    301,
    309,
    316,
    324,
    332,
    340,
    348,
    357,
    365,
    374,
    383,
    392,
    402,
    412,
    422,
    432,
    442,
    453,
    464,
    475,
    487,
    499,
    511,
    523,
    536,
    549,
    562,
    576,
    590,
    604,
    619,
    634,
    649,
    665,
    681,
    698,
    715,
    732,
    750,
    768,
    787,
    806,
    825,
    845,
    866,
    887,
    909,
    931,
    953,
    976,
)


@dataclass(frozen=True)
class Design:
    vref: float
    vnom: float
    vdac_min: float
    vdac_max: float
    vdac_nom: float
    vout_span: float
    r2: float

    def validate(self) -> None:
        if self.vref <= 0:
            raise ValueError("VREF must be positive")
        if self.vnom <= 0:
            raise ValueError("nominal VOUT must be positive")
        if self.vdac_max <= self.vdac_min:
            raise ValueError("maximum DAC voltage must exceed minimum DAC voltage")
        if not self.vdac_min <= self.vdac_nom <= self.vdac_max:
            raise ValueError("nominal DAC voltage must be inside the DAC range")
        if self.vout_span <= 0:
            raise ValueError("required VOUT span must be positive")
        if self.r2 <= 0:
            raise ValueError("R2 must be positive")

    @property
    def vdac_span(self) -> float:
        return self.vdac_max - self.vdac_min

    @property
    def ideal_r1(self) -> float:
        ratio = self.vout_span / self.vdac_span
        current_term = self.vnom - self.vref + (self.vdac_nom - self.vref) * ratio
        return current_term * self.r2 / self.vref

    @property
    def ideal_r3(self) -> float:
        return self.ideal_r1 * self.vdac_span / self.vout_span

    def vout(self, vdac: float, r1: float | None = None, r3: float | None = None) -> float:
        r1 = self.ideal_r1 if r1 is None else r1
        r3 = self.ideal_r3 if r3 is None else r3
        return self.vref + r1 * (self.vref / self.r2 - (vdac - self.vref) / r3)


def nearest_standard(value: float, series: tuple[int, ...]) -> float:
    if value <= 0:
        raise ValueError("resistance must be positive")
    exponent = math.floor(math.log10(value)) - 2
    candidates = []
    for decade in range(exponent - 1, exponent + 3):
        candidates.extend(base * (10**decade) for base in series)
    return min(candidates, key=lambda candidate: abs(math.log(candidate / value)))


def resistor_text(ohms: float) -> str:
    if ohms >= 1_000_000:
        return f"{ohms / 1_000_000:.6g} MOhm"
    if ohms >= 1_000:
        return f"{ohms / 1_000:.6g} kOhm"
    return f"{ohms:.6g} Ohm"


def print_results(design: Design) -> None:
    design.validate()
    r1 = design.ideal_r1
    r3 = design.ideal_r3
    if r1 <= 0 or r3 <= 0:
        raise ValueError("inputs produce a non-positive resistor; check VOUT, VREF, and DAC voltages")
    vlow = design.vout(design.vdac_max)
    vhigh = design.vout(design.vdac_min)
    imax_dac = max(
        abs((design.vdac_min - design.vref) / r3),
        abs((design.vdac_max - design.vref) / r3),
    )

    print("Ideal network")
    print(f"  R1: {resistor_text(r1)}")
    print(f"  R2: {resistor_text(design.r2)} (selected)")
    print(f"  R3: {resistor_text(r3)}")
    print("")
    print("Expected output")
    print(f"  VOUT at nominal DAC: {design.vout(design.vdac_nom):.6f} V")
    print(f"  VOUT at DAC minimum: {vhigh:.6f} V")
    print(f"  VOUT at DAC maximum: {vlow:.6f} V")
    print(f"  Full output span:    {vhigh - vlow:.6f} V")
    print(f"  Maximum DAC current: {imax_dac * 1e6:.6f} uA")
    print("")
    print("Nearest standard values")
    print(f"  R1 E24/E96: {resistor_text(nearest_standard(r1, E24))} / "
          f"{resistor_text(nearest_standard(r1, E96))}")
    print(f"  R3 E24/E96: {resistor_text(nearest_standard(r3, E24))} / "
          f"{resistor_text(nearest_standard(r3, E96))}")


def build_workbook(path: Path, design: Design) -> None:
    try:
        from openpyxl import Workbook
        from openpyxl.chart import LineChart, Reference
        from openpyxl.formatting.rule import CellIsRule
        from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
        from openpyxl.utils import get_column_letter
        from openpyxl.worksheet.datavalidation import DataValidation
    except ImportError as exc:
        raise RuntimeError(
            "Excel generation requires openpyxl; run: python3 -m pip install openpyxl"
        ) from exc

    design.validate()
    workbook = Workbook()
    sheet = workbook.active
    sheet.title = "Margin Calculator"
    workbook.calculation.fullCalcOnLoad = True
    workbook.calculation.forceFullCalc = True
    workbook.calculation.calcMode = "auto"

    navy = "1F4E78"
    blue = "D9EAF7"
    yellow = "FFF2CC"
    green = "E2F0D9"
    red = "F4CCCC"
    white = "FFFFFF"
    gray = "666666"
    thin = Side(style="thin", color="B7B7B7")

    sheet.merge_cells("A1:F1")
    sheet["A1"] = "Voltage Regulator DAC Margining Calculator"
    sheet["A1"].font = Font(size=16, bold=True, color=white)
    sheet["A1"].fill = PatternFill("solid", fgColor=navy)
    sheet["A1"].alignment = Alignment(horizontal="center")
    sheet.row_dimensions[1].height = 26
    sheet.merge_cells("A2:F2")
    sheet["A2"] = "Yellow cells are design inputs or editable resistor selections."
    sheet["A2"].font = Font(italic=True, color=gray)

    sheet["A3"] = "Design input"
    sheet["B3"] = "Value"
    sheet["C3"] = "Unit"
    sheet["E3"] = "Calculated result"
    sheet["F3"] = "Value"
    for cell in ("A3", "B3", "C3", "E3", "F3"):
        sheet[cell].font = Font(bold=True, color=white)
        sheet[cell].fill = PatternFill("solid", fgColor=navy)

    inputs = (
        (4, "Regulator feedback reference", design.vref, "V"),
        (5, "Nominal regulator output", design.vnom, "V"),
        (6, "DAC minimum voltage", design.vdac_min, "V"),
        (7, "DAC maximum voltage", design.vdac_max, "V"),
        (8, "DAC voltage at nominal VOUT", design.vdac_nom, "V"),
        (9, "Required full VOUT span", design.vout_span, "V"),
        (10, "R2 (FB to ground)", design.r2, "Ohm"),
        (11, "DAC resolution", 12, "bits"),
    )
    for row, label, value, unit in inputs:
        sheet.cell(row, 1, label)
        sheet.cell(row, 2, value)
        sheet.cell(row, 3, unit)
        sheet.cell(row, 2).fill = PatternFill("solid", fgColor=yellow)
        sheet.cell(row, 2).border = Border(bottom=thin)

    sheet["A13"] = "Selected R1"
    sheet["B13"] = "=F4"
    sheet["C13"] = "Ohm"
    sheet["A14"] = "Selected R3"
    sheet["B14"] = "=F5"
    sheet["C14"] = "Ohm"
    for row in (13, 14):
        sheet.cell(row, 1).fill = PatternFill("solid", fgColor=blue)
        sheet.cell(row, 2).fill = PatternFill("solid", fgColor=yellow)
        sheet.cell(row, 2).border = Border(bottom=thin)

    outputs = (
        (4, "Ideal R1", "=(($B$5-$B$4)+($B$8-$B$4)*$B$9/($B$7-$B$6))*$B$10/$B$4", "Ohm"),
        (5, "Ideal R3", "=F4*($B$7-$B$6)/$B$9", "Ohm"),
        (6, "R3 / R1", "=F5/F4", "ratio"),
        (7, "VOUT at DAC minimum", "=$B$4+$B$13*($B$4/$B$10-($B$6-$B$4)/$B$14)", "V"),
        (8, "VOUT at DAC maximum", "=$B$4+$B$13*($B$4/$B$10-($B$7-$B$4)/$B$14)", "V"),
        (9, "Actual full VOUT span", "=F7-F8", "V"),
        (10, "Actual nominal VOUT", "=$B$4+$B$13*($B$4/$B$10-($B$8-$B$4)/$B$14)", "V"),
        (11, "Nominal error", "=F10-$B$5", "V"),
        (12, "Peak DAC current", "=MAX(ABS(($B$6-$B$4)/$B$14),ABS(($B$7-$B$4)/$B$14))*1000000", "uA"),
        (13, "DAC full-scale codes", "=2^$B$11", "count"),
    )
    for row, label, formula, unit in outputs:
        sheet.cell(row, 5, label)
        sheet.cell(row, 6, formula)
        sheet.cell(row, 6).fill = PatternFill("solid", fgColor=green)
        sheet.cell(row, 7, unit)

    sheet["A16"] = "Input check"
    sheet["B16"] = (
        '=IF(AND(B4>0,B5>0,B7>B6,B8>=B6,B8<=B7,B9>0,B10>0,B11>=1,B11<=32,'
        'B13>0,B14>0),"OK","CHECK INPUTS")'
    )
    sheet["A17"] = "Nominal-point check"
    sheet["B17"] = '=IF(ABS(F11)<0.001,"OK","VOUT differs from target")'
    sheet["A18"] = "DAC requirement"
    sheet["B18"] = "Buffered DAC must both source and sink current"
    for row in (16, 17):
        sheet.cell(row, 2).fill = PatternFill("solid", fgColor=green)
    sheet.conditional_formatting.add("B16:B17", CellIsRule(operator="notEqual", formula=['"OK"'], fill=PatternFill("solid", fgColor=red)))

    sheet.merge_cells("A20:G20")
    sheet["A20"] = (
        "Formula: VOUT = VREF + R1 × [VREF/R2 - (VDAC - VREF)/R3]. "
        "R1 and R3 are solved from the nominal point and required full DAC-to-output span."
    )
    sheet["A20"].alignment = Alignment(wrap_text=True)
    sheet.row_dimensions[20].height = 34

    positive = DataValidation(type="decimal", operator="greaterThan", formula1="0", allow_blank=False)
    positive.error = "Enter a positive value."
    positive.errorTitle = "Invalid input"
    positive.prompt = "Enter a positive number."
    positive.promptTitle = "Design input"
    sheet.add_data_validation(positive)
    positive.add("B4:B5")
    positive.add("B9:B10")
    positive.add("B13:B14")
    bits = DataValidation(type="whole", operator="between", formula1="1", formula2="32")
    sheet.add_data_validation(bits)
    bits.add("B11")

    for column, width in {"A": 34, "B": 20, "C": 11, "D": 3, "E": 25, "F": 18, "G": 10}.items():
        sheet.column_dimensions[column].width = width
    for row in range(4, 15):
        sheet.cell(row, 2).number_format = "0.000000"
        sheet.cell(row, 6).number_format = "0.000000"
    sheet.freeze_panes = "A4"

    sweep = workbook.create_sheet("DAC Sweep")
    sweep.merge_cells("A1:E1")
    sweep["A1"] = "DAC Sweep"
    sweep["A1"].font = Font(size=16, bold=True, color=white)
    sweep["A1"].fill = PatternFill("solid", fgColor=navy)
    sweep["A1"].alignment = Alignment(horizontal="center")
    sweep["A3"] = "Each point interpolates the programmed DAC range; output uses the selected R1/R3."
    sweep.merge_cells("A3:E3")
    headers = ("Fraction", "DAC code", "VDAC (V)", "VOUT (V)", "Margin from nominal (V)")
    for column, header in enumerate(headers, 1):
        cell = sweep.cell(5, column, header)
        cell.font = Font(bold=True, color=white)
        cell.fill = PatternFill("solid", fgColor=navy)
    for index in range(101):
        row = 6 + index
        sweep.cell(row, 1, index / 100)
        sweep.cell(row, 2, f"=ROUND(A{row}*(2^'Margin Calculator'!$B$11-1),0)")
        sweep.cell(
            row,
            3,
            f"='Margin Calculator'!$B$6+A{row}*('Margin Calculator'!$B$7-'Margin Calculator'!$B$6)",
        )
        sweep.cell(
            row,
            4,
            f"='Margin Calculator'!$B$4+'Margin Calculator'!$B$13*"
            f"('Margin Calculator'!$B$4/'Margin Calculator'!$B$10"
            f"-(C{row}-'Margin Calculator'!$B$4)/'Margin Calculator'!$B$14)",
        )
        sweep.cell(row, 5, f"=D{row}-'Margin Calculator'!$B$5")
    sweep.freeze_panes = "A6"
    for column, width in enumerate((13, 14, 15, 15, 23), 1):
        sweep.column_dimensions[get_column_letter(column)].width = width
    for row in range(6, 107):
        sweep.cell(row, 1).number_format = "0%"
        for column in range(3, 6):
            sweep.cell(row, column).number_format = "0.000000"

    chart = LineChart()
    chart.title = "VOUT versus DAC command"
    chart.y_axis.title = "VOUT (V)"
    chart.x_axis.title = "DAC command (%)"
    chart.height = 10
    chart.width = 20
    chart.add_data(Reference(sweep, min_col=4, min_row=5, max_row=106), titles_from_data=True)
    chart.set_categories(Reference(sweep, min_col=1, min_row=6, max_row=106))
    sweep.add_chart(chart, "G5")

    notes = workbook.create_sheet("Notes")
    notes.column_dimensions["A"].width = 28
    notes.column_dimensions["B"].width = 105
    notes["A1"] = "Voltage regulator margining notes"
    notes["A1"].font = Font(size=16, bold=True, color=white)
    notes["A1"].fill = PatternFill("solid", fgColor=navy)
    note_rows = (
        ("Source", "TI E2E Precision Hub: Give your voltage regulator the margin it deserves"),
        ("Article URL", "https://e2e.ti.com/blogs_/archives/b/precisionhub/posts/give-your-voltage-regulator-the-margin-it-deserves"),
        ("Topology", "R1 connects VOUT to FB; R2 connects FB to ground; R3 connects the DAC output to FB."),
        ("Required DAC", "Use a buffered voltage-output DAC able to both source and sink the calculated peak current."),
        ("Direction", "A higher DAC voltage lowers VOUT; a lower DAC voltage raises VOUT."),
        ("Margin definition", "The requested margin is the full VOUT change from DAC minimum to DAC maximum."),
        ("Nominal point", "At the nominal DAC voltage the ideal values produce the nominal VOUT."),
        ("Selected resistors", "Replace B13/B14 with real resistor values. The workbook recalculates output and the sweep."),
        ("Ignored non-idealities", "Regulator FB input current, DAC offset/gain errors, and resistor tolerance are not included."),
        ("Example", "The article's 1.246 V / 5 V / 0-2.5 V / 1 V-span / 50 kOhm design gives R1=150.706 kOhm and R3=376.765 kOhm."),
    )
    for row, (label, value) in enumerate(note_rows, 3):
        notes.cell(row, 1, label).font = Font(bold=True)
        notes.cell(row, 2, value).alignment = Alignment(wrap_text=True, vertical="top")
        notes.row_dimensions[row].height = 32

    path.parent.mkdir(parents=True, exist_ok=True)
    workbook.save(path)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Calculate the R1/R3 network for DAC margining of an adjustable voltage regulator."
    )
    parser.add_argument("--vref", type=float, default=1.246, help="regulator feedback reference in volts")
    parser.add_argument("--vnom", type=float, default=5.0, help="nominal regulator output in volts")
    parser.add_argument("--vdac-min", type=float, default=0.0, help="minimum DAC output in volts")
    parser.add_argument("--vdac-max", type=float, default=2.5, help="maximum DAC output in volts")
    parser.add_argument("--vdac-nom", type=float, default=1.25, help="DAC voltage for nominal VOUT")
    parser.add_argument("--vout-span", type=float, default=1.0, help="required full VOUT span in volts")
    parser.add_argument("--r2", type=float, default=50_000.0, help="selected FB-to-ground R2 in ohms")
    parser.add_argument("--xlsx", type=Path, help="also create an editable Excel workbook at this path")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    design = Design(
        vref=args.vref,
        vnom=args.vnom,
        vdac_min=args.vdac_min,
        vdac_max=args.vdac_max,
        vdac_nom=args.vdac_nom,
        vout_span=args.vout_span,
        r2=args.r2,
    )
    try:
        print_results(design)
        if args.xlsx:
            build_workbook(args.xlsx, design)
            print(f"\nCreated workbook: {args.xlsx}")
    except (ValueError, RuntimeError) as exc:
        raise SystemExit(f"error: {exc}") from exc
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
