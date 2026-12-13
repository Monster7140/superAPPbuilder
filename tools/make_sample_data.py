"""Generates the sample workbooks used by the examples and the unit tests.

Requires openpyxl (only for regenerating the files; the app itself never needs Python).
Usage: python tools/make_sample_data.py
"""
import datetime
import os
import random

from openpyxl import Workbook
from openpyxl.styles import Font

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def sales_workbook(path, rows=240, seed=7):
    random.seed(seed)
    wb = Workbook()
    ws = wb.active
    ws.title = "Sales"
    # Title rows above the real header, like many hand-made workbooks.
    ws["A1"] = "Sales Report 2024"
    ws["A1"].font = Font(bold=True, size=14)
    ws["A2"] = "Exported from the ERP system"
    ws.append([])
    ws.append(["Order ID", "Date", "Region", "Product", "Category", "Quantity", "Unit Price", "Amount", "Sales Rep"])
    regions = ["North", "South", "East", "West"]
    products = [("Laptop", "Electronics", 950.0), ("Monitor", "Electronics", 220.0), ("Desk", "Furniture", 310.0),
                ("Chair", "Furniture", 140.0), ("Paper", "Office", 6.5), ("Pens", "Office", 3.2), ("Printer", "Electronics", 180.0)]
    reps = ["Alice", "Bob", "Chen", "Diana", "Emil"]
    start = datetime.date(2024, 1, 1)
    for i in range(rows):
        p, cat, price = random.choice(products)
        qty = random.randint(1, 20)
        d = start + datetime.timedelta(days=random.randint(0, 364))
        amount = round(qty * price * random.uniform(0.9, 1.1), 2)
        if i == 17:
            amount = amount * 40  # an outlier for the analysis to find
        region = random.choice(regions)
        if i in (5, 6):
            region = region.lower() + " "  # inconsistent spelling
        ws.append([1000 + i, d, region, p, cat, qty, price, amount, random.choice(reps) if i % 37 else None])
    for row in ws.iter_rows(min_row=5, min_col=2, max_col=2):
        for c in row:
            c.number_format = "yyyy-mm-dd"

    ws2 = wb.create_sheet("Customers")
    ws2.append(["Customer", "City", "Segment", "Credit Limit", "Active"])
    for i, (name, city) in enumerate([("Acme Ltd", "Boston"), ("Globex", "Chicago"), ("Initech", "Austin"), ("Umbrella", "Denver"),
                                      ("Hooli", "San Jose"), ("Vehement", "Seattle"), ("Stark", "New York")]):
        ws2.append([name, city, ["SMB", "Enterprise", "Public"][i % 3], (i + 1) * 5000, i % 4 != 3])

    ws3 = wb.create_sheet("Targets")
    ws3.append(["Region", "Q1", "Q2", "Q3", "Q4"])
    for r in ["North", "South", "East", "West"]:
        ws3.append([r] + [random.randint(40, 90) * 1000 for _ in range(4)])

    ws4 = wb.create_sheet("Notes")  # mostly empty sheet with free text
    ws4["B3"] = "Prices include VAT"
    ws4["B4"] = "Quantities are units"
    wb.save(path)


def test_workbook(path):
    wb = Workbook()
    ws = wb.active
    ws.title = "Mixed"
    ws.append(["Monthly KPI sheet"])        # title row
    ws.append([])
    ws.append(["Name", "Score", "Ratio", "Joined", "Zip", "Flag", "Amount Text", "Name"])  # duplicate header
    ws.append(["Ann", 10, 0.5, datetime.date(2023, 5, 1), "02134", True, "1,234.50", "x"])
    ws.append(["Bob", 20, 0.25, datetime.date(2023, 6, 15), "10001", False, "$99", "y"])
    ws.append(["Cara", None, 1.5, datetime.datetime(2023, 7, 2, 0, 0), "94105", True, "n/a", "z"])
    ws.append([None, None, None, None, None, None, None, None])  # empty row is skipped
    ws.append(["Dan", 40, 2, datetime.date(2023, 8, 20), "60601", False, "12%", "w"])
    ws["B4"].number_format = "0"
    ws2 = wb.create_sheet("Unicode Sheet")
    ws2.append(["Ciudad", "Población", "Größe"])
    ws2.append(["Zürich", 421878, 87.88])
    ws2.append(["São Paulo", 12325232, 1521.11])
    ws2.append(["東京", 13960000, 2194.07])
    ws3 = wb.create_sheet("NoHeader")
    for i in range(1, 6):
        ws3.append([i, i * i, i * 0.5])
    wb.save(path)


if __name__ == "__main__":
    os.makedirs(os.path.join(ROOT, "examples"), exist_ok=True)
    os.makedirs(os.path.join(ROOT, "tests", "data"), exist_ok=True)
    sales_workbook(os.path.join(ROOT, "examples", "sales_data.xlsx"))
    sales_workbook(os.path.join(ROOT, "tests", "data", "sales.xlsx"), rows=60, seed=3)
    test_workbook(os.path.join(ROOT, "tests", "data", "mixed.xlsx"))
    print("sample workbooks written")
