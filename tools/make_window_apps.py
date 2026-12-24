#!/usr/bin/env python3
"""Generates the examples about pages, windows and pop-up dialogs in examples/:

    customer_desk.sgab    a sidebar app: customers, deals and tasks, with dialogs and a window per job (JavaScript + VBA)
    book_shop.sgab        a website-like app: top menu with drop-down menus, Back and Forward, a page per book (JavaScript + C#)
    window_gallery.sgab   the same dialog opened from all seven languages, and everything that works without code

    python3 tools/make_window_apps.py

Only the Python standard library is needed. The data is made up and the same on every run.
"""
import itertools
import random

import make_example_apps as base
from make_example_apps import DEMO_DATES, INK, MUTED, SETTINGS, W, day, dialog, fields, form, module, write


# =================================================================== Customer Desk
def customer_desk():
    accent = "#0369A1"
    rnd = random.Random(31)
    customers = [
        ("Adatum Hotels", "Nora Klein", "nora@adatum.example", "+49 40 555 0101", "Hamburg", "Key account"), ("Bellows College", "Sam Okafor", "sam@bellows.example", "+44 113 555 0102", "Leeds", "Education"),
        ("City Power & Light", "Ana Silva", "ana@citypower.example", "+351 22 555 0103", "Porto", "Key account"), ("Fourth Coffee", "Jo Chen", "jo@fourthcoffee.example", "+1 206 555 0104", "Seattle", "Retail"),
        ("Lamna Healthcare", "Iris Vogel", "iris@lamna.example", "+43 1 555 0105", "Vienna", "Health"), ("Margie's Travel", "Margie Dow", "margie@travel.example", "+353 1 555 0106", "Dublin", "Retail"),
        ("Proseware", "Liu Wei", "liu@proseware.example", "+65 5550 0107", "Singapore", "Education"), ("Trey Research", "Tariq Aziz", "tariq@trey.example", "+1 617 555 0108", "Boston", "Health"),
        ("Wide World Importers", "Eva Lund", "eva@wideworld.example", "+45 3555 0109", "Copenhagen", "Key account"), ("Wingtip Toys", "Mia Larsen", "mia@wingtip.example", "+45 8655 0110", "Aarhus", "Retail")]
    stages = ["Lead", "Offer", "Negotiation", "Won", "Lost"]
    what = ["Support contract", "Licences", "Training days", "Data migration", "New dashboard", "Hardware refresh", "Pilot project"]
    deals = []
    for i in range(26):
        stage = rnd.choice(["Lead", "Lead", "Offer", "Offer", "Negotiation", "Won", "Won", "Lost"])
        closes = day(-rnd.randint(3, 120)) if stage in ("Won", "Lost") else day(rnd.randint(4, 90))
        deals.append((rnd.choice(what), rnd.choice(customers)[0], stage, rnd.randint(8, 240) * 100, closes))
    subjects = {"Call": ["Ask about the offer", "Answer the open question", "Talk about next year"], "Meeting": ["Show the new version", "Kick-off", "Yearly review"], "Email": ["Send the price list", "Send the minutes", "Confirm the date"]}
    tasks = []
    for i in range(24):
        kind = rnd.choice(list(subjects))
        due = -rnd.randint(1, 40) if i < 13 else rnd.randint(0, 14)
        tasks.append((day(due), rnd.choice(customers)[0], kind, rnd.choice(subjects[kind]), 1 if i < 11 else 0))
    tasks.sort()

    home = form("Home", "Home", [
        W("AppBar", "barHome", 0, 0, 1000, 64, title="Good to see you", subtitle="What needs you today", icon="house", actions=["New task|plus"], accent=accent),
        W("KpiCard", "kpiPipeline", 20, 80, 230, 88, title="Open deals", prefix="$ ", accent=accent, bindQuery="SELECT IFNULL(SUM(Amount), 0) FROM Deals WHERE Stage NOT IN ('Won', 'Lost')"),
        W("KpiCard", "kpiWon", 263, 80, 230, 88, title="Won in 90 days", prefix="$ ", accent="#059669", bindQuery="SELECT IFNULL(SUM(Amount), 0) FROM Deals WHERE Stage = 'Won' AND Closes >= date('now', 'localtime', '-90 days')"),
        W("KpiCard", "kpiLate", 506, 80, 230, 88, title="Late tasks", accent="#DC2626", bindQuery="SELECT COUNT(*) FROM Tasks WHERE Done = 0 AND Due < date('now', 'localtime')"),
        W("KpiCard", "kpiCustomers", 749, 80, 231, 88, title="Customers", accent="#7C3AED", bindQuery="SELECT COUNT(*) FROM Customers"),
        W("Card", "cardToday", 20, 184, 470, 496, title="Next tasks", subtitle="Click one to open its customer in a window", icon="calendar-days", accent=accent),
        W("CardList", "listToday", 32, 256, 446, 412, leading="avatar", rowHeight=60, accent=accent,
          bindQuery="SELECT Customer, Kind || ': ' || Subject, substr(Due, 6) FROM Tasks WHERE Done = 0 ORDER BY Due, _id LIMIT 12"),
        W("Chart", "chartStages", 510, 184, 470, 240, chartType="hbar", title="Money per stage",
          bindQuery="SELECT Stage, SUM(Amount) FROM Deals WHERE Stage NOT IN ('Won', 'Lost') GROUP BY 1 ORDER BY 2 DESC"),
        W("Chart", "chartWon", 510, 440, 470, 240, chartType="bar", title="Won per month", bindQuery="SELECT substr(Closes, 1, 7), SUM(Amount) FROM Deals WHERE Stage = 'Won' GROUP BY 1 ORDER BY 1"),
    ], 1000, 700, icon="house")
    people = form("Customers", "Customers", [
        W("AppBar", "barCustomers", 0, 0, 1000, 64, title="Customers", subtitle="Double-click a customer to open it in a window of its own", icon="users", actions=["New customer|user-plus"], accent=accent),
        W("SearchBox", "txtFind", 20, 80, 300, 34, placeholder="Search name, city, segment...", targetGrid="gridCustomers"),
        W("Button", "btnOpenCustomer", 560, 80, 140, 34, text="Open window", variant="primary", icon="app-window", accent=accent),
        W("Button", "btnEditCustomer", 710, 80, 120, 34, text="Edit", variant="outline", icon="pencil", accent=accent),
        W("Button", "btnDeleteCustomer", 840, 80, 140, 34, text="Delete", variant="outline", icon="trash", accent="#DC2626"),
        W("DataGrid", "gridCustomers", 20, 128, 960, 552, bindTable="Customers", editable=False, selectionMode="rows", showStatusBar=True,
          columnSettings="Customer | width=190\nContact | width=130\nEmail | width=190\nPhone | width=140\nCity | width=110\nSegment | type=badge | width=120"),
    ], 1000, 700, icon="users", menuGroup="Sales")
    deals_form = form("Deals", "Deals", [
        W("AppBar", "barDeals", 0, 0, 1000, 64, title="Deals", subtitle="From the first call to the signature", icon="handshake", actions=["New deal|plus"], accent=accent),
        W("TabBar", "tabStage", 20, 80, 560, 36, items=["Open"] + stages, tabStyle="segmented", accent=accent),
        W("Button", "btnEditDeal", 840, 80, 140, 34, text="Edit deal", variant="primary", icon="pencil", accent=accent),
        W("DataGrid", "gridDeals", 20, 130, 960, 550, bindQuery="SELECT _id AS No, Deal, Customer, Stage, Amount, Closes FROM Deals ORDER BY Closes", editable=False, selectionMode="rows", showTotals=True, showStatusBar=True,
          columnSettings="No | width=60\nDeal | width=190\nCustomer | width=200\nStage | type=badge | width=120\nAmount | format=$#,##0 | total=sum | width=130\nCloses | format=d mmm yyyy | width=130"),
    ], 1000, 700, icon="handshake", menuGroup="Sales")
    tasks_form = form("Tasks", "Tasks", [
        W("AppBar", "barTasks", 0, 0, 1000, 64, title="Tasks", subtitle="Calls, meetings and emails", icon="calendar-days", actions=["New task|plus"], accent=accent),
        W("ToggleSwitch", "swDone", 20, 84, 240, 28, text="Show finished tasks", accent=accent),
        W("Button", "btnFinish", 820, 80, 160, 34, text="Mark as done", variant="success", icon="check"),
        W("DataGrid", "gridTasks", 20, 130, 960, 550, bindQuery="SELECT _id AS No, Due, Customer, Kind, Subject, CASE Done WHEN 1 THEN 'Done' ELSE 'Open' END AS State FROM Tasks ORDER BY Due DESC", editable=False, selectionMode="rows",
          showStatusBar=True, columnSettings="No | width=60\nDue | format=ddd d mmm | width=120\nCustomer | width=200\nKind | type=badge | width=100\nSubject | width=260\nState | type=badge | width=90"),
    ], 1000, 700, icon="calendar-days", menuGroup="Work")

    note = W("TextEdit", "memoNotes", 0, 0, 380, 420, text="")
    notes = form("Notes", "Notes", [note], 380, 420, opensAs="window", inMenu="yes", icon="notebook-pen", menuGroup="Work", background="#FEF9C3")
    window = form("CustomerWindow", "Customer", [
        W("Card", "cardWho", 16, 16, 588, 118, title="", subtitle="", icon="user", accent=accent),
        W("Label", "lblWho", 36, 88, 548, 34, text="", textColor=MUTED, wordWrap=True),
        W("Card", "cardWhat", 16, 146, 286, 300, title="Deals", subtitle="", icon="handshake", accent="#059669"),
        W("CardList", "listDeals", 24, 206, 270, 232, leading="none", rowHeight=54, prefix="$ ", accent="#059669"),
        W("Card", "cardWhen", 318, 146, 286, 300, title="Tasks", subtitle="", icon="calendar-days", accent=accent),
        W("Timeline", "tlTasks", 334, 206, 256, 232, accent=accent),
        W("Button", "btnWindowDeal", 16, 460, 130, 36, text="New deal", variant="secondary", icon="plus", accent=accent),
        W("Button", "btnWindowTask", 156, 460, 130, 36, text="New task", variant="secondary", icon="plus", accent=accent),
        W("Button", "btnWindowClose", 494, 460, 110, 36, text="Close", variant="outline", accent=accent, action="closeForm", actionArg=""),
    ], 620, 512, opensAs="window")

    error = lambda name, y, w: [W("Label", name, 24, y, w, 24, text="", textColor="#DC2626")]
    customer_dialog = dialog("CustomerDialog", "Customer", fields([
        ("Name", "LineEdit", "txtName", {}), ("Contact", "LineEdit", "txtContact", {}), ("Email", "LineEdit", "txtEmail", {"placeholder": "name@company.example"}), ("Phone", "LineEdit", "txtPhone", {}),
        ("City", "LineEdit", "txtCity", {}), ("Segment", "ComboBox", "cboSegment", {"items": ["Key account", "Education", "Health", "Retail"]})]) + error("lblNameError", 276, 410),
        458, 364, "Save", accent=accent, icon="save")
    deal_dialog = dialog("DealDialog", "Deal", fields([
        ("Deal", "LineEdit", "txtDeal", {"placeholder": "What do they buy?"}), ("Customer", "ComboBox", "cboDealCustomer", {"itemsTable": "Customers", "itemsColumn": "Customer"}),
        ("Stage", "ComboBox", "cboStage", {"items": stages}), ("Amount", "DoubleSpinBox", "spnAmount", {"prefix": "$ ", "minimum": 0.0}), ("Closes", "DateEdit", "dtCloses", {})])
        + error("lblDealError", 234, 410), 458, 322, "Save", accent=accent, icon="save")
    task_dialog = dialog("TaskDialog", "New task", fields([
        ("Customer", "ComboBox", "cboTaskCustomer", {"itemsTable": "Customers", "itemsColumn": "Customer"}), ("Kind", "ComboBox", "cboKind", {"items": ["Call", "Meeting", "Email"]}),
        ("Subject", "LineEdit", "txtSubject", {}), ("Due", "DateEdit", "dtDue", {})]) + error("lblTaskError", 192, 410), 458, 280, "Add task", accent=accent, icon="plus")

    js = DEMO_DATES + r'''
// Customer Desk: the pages, the customer window and the notes. The dialogs are in the VBA module Dialogs.
// Home, Customers, Deals and Tasks are pages of the sidebar. CustomerWindow and Notes open as windows
// next to the main window. CustomerDialog, DealDialog and TaskDialog pop up and wait for an answer.
var shownCustomer = "";

function app_start() {
    moveDemoDates([["Deals", "Closes"], ["Tasks", "Due"]]);
}
function sqlText(s) { return "'" + String(s).replace(/'/g, "''") + "'"; }

// ---- a click opens the customer in a window
function listToday_selected(customer) { openCustomer(customer); }
function gridCustomers_doubleClicked() { btnOpenCustomer_clicked(); }
function btnOpenCustomer_clicked() {
    var c = db.current("Customers");
    if (c && c.Customer) openCustomer(c.Customer); else app.message("Select a customer first.");
}
// The value goes to CustomerWindow_opened. An open window comes to the front and shows the other customer.
function openCustomer(name) { app.openWindow("CustomerWindow", name); }

function CustomerWindow_opened(name) {
    shownCustomer = name || shownCustomer;
    showCustomer();
}
function showCustomer() {
    var c = db.query("SELECT * FROM Customers WHERE Customer = ?", [shownCustomer])[0];
    if (!c) { CustomerWindow.close(); return; }
    CustomerWindow.title = c.Customer;
    cardWho.title = c.Customer;
    cardWho.set("subtitle", c.Segment + ", " + c.City);
    lblWho.text = c.Contact + "   " + c.Email + "   " + c.Phone;
    listDeals.set("bindQuery", "SELECT Deal, Stage || ', ' || Closes, Amount FROM Deals WHERE Customer = " + sqlText(c.Customer) + " ORDER BY Closes DESC");
    tlTasks.set("bindQuery", "SELECT Subject, Due, Kind || CASE Done WHEN 1 THEN ', done' ELSE '' END FROM Tasks WHERE Customer = " + sqlText(c.Customer) + " ORDER BY Due DESC LIMIT 5");
}

// ---- the dialogs, opened from the pages and from the window
function barHome_action() { app.openDialog("TaskDialog"); }
function barTasks_action() { app.openDialog("TaskDialog"); }
function barDeals_action() { app.openDialog("DealDialog"); }
function barCustomers_action() {
    if (app.openDialog("CustomerDialog") === "ok") openCustomer(txtName.text.trim());
}
function btnEditCustomer_clicked() {
    var c = db.current("Customers");
    if (!c || !c.Customer) { app.message("Select a customer first."); return; }
    if (app.openDialog("CustomerDialog", c) === "ok" && shownCustomer == c.Customer) { shownCustomer = txtName.text.trim(); if (app.isOpen("CustomerWindow")) showCustomer(); }
}
function gridDeals_doubleClicked() { btnEditDeal_clicked(); }
function btnEditDeal_clicked() {
    var row = gridDeals.selectedRow();
    if (!row || !row.No) { app.message("Select a deal first."); return; }
    app.openDialog("DealDialog", db.query("SELECT * FROM Deals WHERE _id = ?", [row.No])[0]);
}
function btnWindowDeal_clicked() { if (app.openDialog("DealDialog", { Customer: shownCustomer }) === "ok") showCustomer(); }
function btnWindowTask_clicked() { if (app.openDialog("TaskDialog", shownCustomer) === "ok") showCustomer(); }

function btnDeleteCustomer_clicked() {
    var c = db.current("Customers");
    if (!c || !c.Customer || !app.confirm("Delete " + c.Customer + " with its deals and tasks?")) return;
    if (shownCustomer == c.Customer) CustomerWindow.close();
    db.begin();
    ["Deals", "Tasks", "Customers"].forEach(function (t) { db.remove(t, "Customer = ?", [c.Customer]); });
    db.commit();
}

// ---- filters
function Deals_load() { tabStage_changed("Open"); }
function tabStage_changed(stage) { gridDeals.setFilter(stage == "Open" ? "Stage NOT IN ('Won', 'Lost')" : "Stage = '" + stage + "'"); }
function Tasks_load() { swDone_changed(); }
function swDone_changed() { gridTasks.setFilter(swDone.checked ? "" : "State = 'Open'"); }
function btnFinish_clicked() {
    var row = gridTasks.selectedRow();
    if (!row || !row.No) { app.message("Select a task first."); return; }
    db.update("Tasks", { Done: 1 }, "_id = ?", [row.No]);
    app.setStatus("Done: " + row.Subject);
}

// ---- the notes: saved when their window closes
function Notes_opened() { memoNotes.text = db.scalar("SELECT Value FROM Settings WHERE Name = 'notes'") || ""; }
function Notes_closed() {
    db.exec("DELETE FROM Settings WHERE Name = 'notes'");
    db.insert("Settings", { Name: "notes", Value: memoNotes.text });
}
'''
    vba = r"""
' The dialogs of Customer Desk (VBA). Each one is opened by app.openDialog in the module Main.
' <Dialog>_Opened fills the fields, the click of its button checks them and saves.
' app.KeepOpen keeps the dialog open when something is missing.
Dim customerBefore, dealNumber

Sub CustomerDialog_Opened(ByVal customer)
    customerBefore = ""
    txtName.Text = "": txtContact.Text = "": txtEmail.Text = "": txtPhone.Text = "": txtCity.Text = ""
    lblNameError.Text = ""
    CustomerDialog.Caption = "New customer"
    If IsObject(customer) Then
        customerBefore = customer("Customer")
        CustomerDialog.Caption = "Edit " & customerBefore
        txtName.Text = customerBefore
        txtContact.Text = customer("Contact")
        txtEmail.Text = customer("Email")
        txtPhone.Text = customer("Phone")
        txtCity.Text = customer("City")
        cboSegment.Value = customer("Segment")
    End If
End Sub

Sub btnCustomerDialogOK_Click()
    Dim name
    name = Trim(txtName.Text)
    If name = "" Then
        lblNameError.Text = "Type a name."
        app.KeepOpen
        Exit Sub
    End If
    If name <> customerBefore And db.Scalar("SELECT COUNT(*) FROM Customers WHERE Customer = ?", name) > 0 Then
        lblNameError.Text = name & " is already in the list."
        app.KeepOpen
        Exit Sub
    End If
    If customerBefore = "" Then
        db.Exec "INSERT INTO Customers (Customer, Contact, Email, Phone, City, Segment) VALUES (?, ?, ?, ?, ?, ?)", Array(name, txtContact.Text, txtEmail.Text, txtPhone.Text, txtCity.Text, cboSegment.Value)
    Else
        db.Begin
        db.Exec "UPDATE Customers SET Customer = ?, Contact = ?, Email = ?, Phone = ?, City = ?, Segment = ? WHERE Customer = ?", Array(name, txtContact.Text, txtEmail.Text, txtPhone.Text, txtCity.Text, cboSegment.Value, customerBefore)
        db.Exec "UPDATE Deals SET Customer = ? WHERE Customer = ?", Array(name, customerBefore)
        db.Exec "UPDATE Tasks SET Customer = ? WHERE Customer = ?", Array(name, customerBefore)
        db.Commit
    End If
End Sub

Sub DealDialog_Opened(ByVal deal)
    dealNumber = 0
    txtDeal.Text = "": lblDealError.Text = "": spnAmount.Value = 0
    cboStage.Value = "Lead"
    dtCloses.Value = DateAdd("d", 30, app.Today())
    DealDialog.Caption = "New deal"
    If IsObject(deal) Then
        cboDealCustomer.Value = deal("Customer")
        If Not IsEmpty(deal("_id")) Then
            dealNumber = deal("_id")
            DealDialog.Caption = "Edit deal " & dealNumber
            txtDeal.Text = deal("Deal")
            cboStage.Value = deal("Stage")
            spnAmount.Value = deal("Amount")
            dtCloses.Value = deal("Closes")
        End If
    End If
End Sub

Sub btnDealDialogOK_Click()
    If Trim(txtDeal.Text) = "" Then
        lblDealError.Text = "Say what the deal is about."
        app.KeepOpen
        Exit Sub
    End If
    If dealNumber = 0 Then
        db.Exec "INSERT INTO Deals (Deal, Customer, Stage, Amount, Closes) VALUES (?, ?, ?, ?, ?)", Array(txtDeal.Text, cboDealCustomer.Value, cboStage.Value, spnAmount.Value, Format(dtCloses.Value, "yyyy-mm-dd"))
    Else
        db.Exec "UPDATE Deals SET Deal = ?, Customer = ?, Stage = ?, Amount = ?, Closes = ? WHERE _id = ?", Array(txtDeal.Text, cboDealCustomer.Value, cboStage.Value, spnAmount.Value, Format(dtCloses.Value, "yyyy-mm-dd"), dealNumber)
    End If
End Sub

Sub TaskDialog_Opened(ByVal customer)
    txtSubject.Text = "": lblTaskError.Text = ""
    If customer <> "" Then cboTaskCustomer.Value = customer
    dtDue.Value = DateAdd("d", 1, app.Today())
End Sub

Sub btnTaskDialogOK_Click()
    If Trim(txtSubject.Text) = "" Then
        lblTaskError.Text = "Type a subject."
        app.KeepOpen
        Exit Sub
    End If
    db.Exec "INSERT INTO Tasks (Due, Customer, Kind, Subject, Done) VALUES (?, ?, ?, ?, 0)", Array(Format(dtDue.Value, "yyyy-mm-dd"), cboTaskCustomer.Value, cboKind.Value, txtSubject.Text)
End Sub
"""
    write("customer_desk", "Customer Desk", [home, people, deals_form, tasks_form, notes, window, customer_dialog, deal_dialog, task_dialog],
          [module("Main", "javascript", js), module("Dialogs", "vba", vba)], {
              "Customers": (["Customer TEXT", "Contact TEXT", "Email TEXT", "Phone TEXT", "City TEXT", "Segment TEXT"], customers),
              "Deals": (["Deal TEXT", "Customer TEXT", "Stage TEXT", "Amount REAL", "Closes DATE"], deals),
              "Tasks": (["Due DATE", "Customer TEXT", "Kind TEXT", "Subject TEXT", "Done INTEGER"], tasks),
              "Settings": SETTINGS}, navigation="sidebar", history=True, colour=accent)


# =================================================================== Book Shop
def book_shop():
    accent = "#9D174D"
    page = "#FFFBF7"
    books = [("The Lantern Keeper", "Ada Marlow", "Fiction", 14.9, 4.6, 0, 9, "A lighthouse, two sisters and a ship that never arrives."), ("Salt and Cedar", "Tomas Reyes", "Fiction", 12.5, 4.2, 1, 4, "A family rebuilds a boat and, slowly, itself."),
             ("Night Train to Oslo", "Ingrid Vale", "Crime", 11.9, 4.4, 0, 12, "One compartment, five passengers, no ticket for the sixth."), ("The Quiet Witness", "Ingrid Vale", "Crime", 12.9, 4.7, 1, 7, "Inspector Holm has a witness who will only write letters."),
             ("A Short History of Maps", "Paul Okoro", "Non-fiction", 21.0, 4.8, 0, 5, "How people drew the world before they had seen it."), ("Bread, Slowly", "Marta Lindgren", "Cooking", 24.5, 4.5, 0, 8, "Forty loaves for people who have time."),
             ("One Pan, Many Evenings", "Leo Santini", "Cooking", 19.9, 4.1, 1, 11, "Dinner with one pan and nothing to wash twice."), ("Gardens on the Roof", "Hana Mori", "Non-fiction", 26.0, 4.3, 1, 3, "Growing food above the traffic."),
             ("Numbers for Dreamers", "Paul Okoro", "Non-fiction", 17.5, 4.6, 0, 6, "Statistics explained with weather, football and luck."), ("The Paper Fox", "Yuki Tan", "Children", 9.9, 4.9, 1, 15, "A fox made of paper is afraid of rain."),
             ("Captain Marmalade", "Rosa Quill", "Children", 8.9, 4.4, 0, 14, "The smallest pirate has the loudest parrot."), ("Under the Glass Hill", "Ada Marlow", "Fiction", 13.9, 4.0, 1, 6, "A town wakes up with a hill it did not have.")]
    row = "Title, Author || ', ' || Category, Price"

    def shelf(name, title, subtitle, icon, sql, text, **more):
        n = name
        return form(name, title, [
            W("Label", "lblHead" + n, 40, 28, 700, 44, text=title, fontSize=22, bold=True, textColor=INK), W("Label", "lblSub" + n, 40, 72, 800, 26, text=text, textColor=MUTED),
            W("CardList", "list" + n, 40, 116, 920, 484, leading="icon", rowHeight=66, prefix="$ ", accent=accent, bindQuery=sql)], 1000, 620, icon=icon, menuGroup="Books", background=page, **more)

    home = form("Home", "Home", [
        W("Card", "cardHero", 40, 32, 920, 210, title="Read something new", subtitle="Twelve books, chosen by people who finished them", icon="book-open", accent=accent, headerStyle="banner",
          text="This app works like a website: one menu for every page, a page for every book, and Back and Forward at the top."),
        W("Button", "btnBrowse", 60, 186, 170, 40, text="See all books", variant="primary", icon="library", accent=accent, action="showForm", actionArg="AllBooks"),
        W("Button", "btnSurprise", 242, 186, 170, 40, text="Surprise me", variant="secondary", icon="sparkles", accent=accent),
        W("Label", "lblBest", 40, 262, 300, 30, text="Readers' favourites", fontSize=14, bold=True, textColor=INK),
        W("CardList", "listBest", 40, 298, 450, 300, leading="number", rowHeight=72, prefix="$ ", accent=accent, bindQuery="SELECT %s FROM Books ORDER BY Rating DESC LIMIT 4" % row),
        W("Label", "lblNew", 510, 262, 300, 30, text="Just arrived", fontSize=14, bold=True, textColor=INK),
        W("CardList", "listNew", 510, 298, 450, 300, leading="number", rowHeight=72, prefix="$ ", accent=accent, bindQuery="SELECT %s FROM Books WHERE New = 1 ORDER BY _id DESC LIMIT 4" % row),
    ], 1000, 620, icon="house", background=page)
    every = shelf("AllBooks", "All books", "", "library", "SELECT %s, 'book-open' FROM Books ORDER BY Title" % row, "Everything on the shelf. Click a book to turn to its page.")
    every["widgets"].append(W("ComboBox", "cboCategory", 740, 40, 220, 34, addAllItem=True, itemsTable="Books", itemsColumn="Category"))
    new = shelf("NewBooks", "New books", "", "sparkles", "SELECT %s, 'sparkles' FROM Books WHERE New = 1 ORDER BY _id DESC" % row, "Fresh from the printer.")
    cheap = shelf("SmallPrices", "Under $ 13", "", "tag", "SELECT %s, 'tag' FROM Books WHERE Price < 13 ORDER BY Price" % row, "Good books for small money.")
    book = form("Book", "Book", [
        W("Card", "cardCover", 40, 32, 300, 420, title="", subtitle="", icon="book-open", accent=accent, headerStyle="banner"),
        W("Icon", "icoCover", 130, 190, 120, 120, icon="book-open", accent=accent, tile="soft"),
        W("Label", "lblTitle", 370, 32, 590, 48, text="", fontSize=22, bold=True, textColor=INK), W("Label", "lblAuthor", 370, 80, 590, 28, text="", fontSize=12, textColor=MUTED),
        W("Rating", "rateBook", 370, 116, 150, 28, readOnly=True, allowHalf=True, showValue=True), W("Badge", "badgeStock", 540, 116, 160, 26, text=""),
        W("Label", "lblAbout", 370, 160, 590, 60, text="", wordWrap=True, fontSize=11, textColor=INK), W("Label", "lblPrice", 370, 232, 200, 44, text="", fontSize=20, bold=True, textColor=accent),
        W("SpinBox", "spnCopies", 370, 292, 90, 40, value=1, minimum=1, maximum=20), W("Button", "btnAdd", 472, 292, 200, 40, text="Put in the basket", variant="primary", icon="shopping-cart", accent=accent),
        W("Button", "btnBackToShelf", 684, 292, 130, 40, text="Back", variant="text", icon="arrow-left", accent=accent, action="back"),
        W("Label", "lblMore", 370, 356, 400, 28, text="", bold=True, textColor=INK), W("CardList", "listMore", 370, 388, 590, 210, leading="icon", rowHeight=62, prefix="$ ", accent=accent),
    ], 1000, 620, inMenu="no", background=page)
    basket = form("Basket", "Basket", [
        W("Label", "lblBasketHead", 40, 28, 700, 44, text="Your basket", fontSize=22, bold=True, textColor=INK),
        W("DataGrid", "gridBasket", 40, 90, 920, 400, bindQuery="SELECT b._id AS No, b.Title, k.Copies, k.Price, ROUND(k.Copies * k.Price, 2) AS Amount FROM Basket k JOIN Books b ON b.Title = k.Title ORDER BY k._id", editable=False,
          selectionMode="rows", showTotals=True, columnSettings="No | hidden\nTitle | width=380\nCopies | total=sum | width=100\nPrice | format=$#,##0.00 | width=120\nAmount | format=$#,##0.00 | total=sum | width=140"),
        W("Button", "btnRemove", 40, 510, 150, 40, text="Remove", variant="outline", icon="trash", accent="#DC2626"),
        W("Button", "btnCheckout", 760, 510, 200, 40, text="Order now", variant="primary", icon="check", accent=accent),
    ], 1000, 620, icon="shopping-cart", background=page)
    orders = form("Orders", "My orders", [
        W("Label", "lblOrdersHead", 40, 28, 700, 44, text="My orders", fontSize=22, bold=True, textColor=INK),
        W("DataGrid", "gridOrders", 40, 90, 920, 500, bindQuery="SELECT _id AS No, Ordered, Name, Address, Books, Total FROM Orders ORDER BY _id DESC", editable=False,
          columnSettings="No | width=60\nOrdered | format=d mmm yyyy | width=120\nName | width=150\nAddress | width=250\nBooks | width=90\nTotal | format=$#,##0.00 | width=120"),
    ], 1000, 620, icon="package", background=page)
    checkout = dialog("CheckoutDialog", "Order now", [W("Label", "lblSum", 24, 18, 410, 28, text="", bold=True, textColor=INK)] + fields([
        ("Name", "LineEdit", "txtBuyer", {}), ("Address", "LineEdit", "txtAddress", {}), ("Gift wrap", "CheckBox", "chkGift", {"text": "Yes, $ 2.50 more"})], y=60)
        + [W("Label", "lblOrderError", 24, 188, 410, 24, text="", textColor="#DC2626")], 458, 276, "Order", accent=accent)
    about = dialog("AboutDialog", "About this shop", [
        W("Icon", "icoAbout", 24, 24, 56, 56, icon="store", accent=accent, tile="soft"), W("Label", "lblAboutHead", 96, 24, 300, 28, text="Book Shop", fontSize=15, bold=True, textColor=INK),
        W("Label", "lblAboutText", 96, 54, 300, 110, wordWrap=True, textColor=MUTED, text="An example of an app that works like a website. The menu shows pages, and this entry opens a dialog. Books and people are invented.")], 420, 240, "Nice", cancel="Close", accent=accent)
    about.update(inMenu="yes", icon="info", menuGroup="Help")

    js = r'''
// Book Shop: one main window, many pages. app.showForm("Book", title) turns to the page of a book; the title
// arrives in Book_opened. Back and Forward (buttons, Alt+Left, Alt+Right) come back to the same book.
var shown = null;

function listBest_selected(title) { openBook(title); }
function listNew_selected(title) { openBook(title); }
function listAllBooks_selected(title) { openBook(title); }
function listNewBooks_selected(title) { openBook(title); }
function listSmallPrices_selected(title) { openBook(title); }
function listMore_selected(title) { openBook(title); }
function openBook(title) { if (title) app.showForm("Book", title); }

function btnSurprise_clicked() { openBook(db.scalar("SELECT Title FROM Books ORDER BY RANDOM() LIMIT 1")); }

function cboCategory_changed(category) {
    listAllBooks.set("bindQuery", "SELECT Title, Author || ', ' || Category, Price, 'book-open' FROM Books" +
                     (!category || category == "(All)" ? "" : " WHERE Category = '" + category.replace(/'/g, "''") + "'") + " ORDER BY Title");
}

function Book_opened(title) {
    shown = db.query("SELECT * FROM Books WHERE Title = ?", [title || "The Lantern Keeper"])[0];
    Book.title = shown.Title;
    cardCover.title = shown.Title;
    cardCover.set("subtitle", shown.Author);
    lblTitle.text = shown.Title;
    lblAuthor.text = "by " + shown.Author + ", " + shown.Category;
    lblAbout.text = shown.About;
    lblPrice.text = "$ " + FormatNumber(shown.Price, 2);
    rateBook.value = shown.Rating;
    badgeStock.text = shown.Stock > 5 ? "In stock" : "Only " + shown.Stock + " left";
    badgeStock.variant = shown.Stock > 5 ? "success" : "warning";
    spnCopies.value = 1;
    lblMore.text = "More " + shown.Category;
    listMore.set("bindQuery", "SELECT Title, Author || ', ' || Category, Price, 'book-open' FROM Books WHERE Category = '" + shown.Category + "' AND Title <> '" + shown.Title.replace(/'/g, "''") + "' ORDER BY Rating DESC LIMIT 3");
}
'''
    cs = r'''
// The basket and the order (C#). CheckoutDialog is a pop-up; its Order button returns "ok".
void Home_load() { ShowBasket(); }

void ShowBasket()
{
    int copies = Convert.ToInt32(db.Scalar("SELECT IFNULL(SUM(Copies), 0) FROM Basket"));
    Basket.Text = copies > 0 ? "Basket (" + copies + ")" : "Basket";      // the title is also the menu entry
    btnCheckout.Enabled = copies > 0;
    btnRemove.Enabled = copies > 0;
}

void btnAdd_Click()
{
    string title = shown["Title"];
    if (Convert.ToInt32(db.Scalar("SELECT COUNT(*) FROM Basket WHERE Title = ?", title)) > 0)
        db.Exec("UPDATE Basket SET Copies = Copies + ? WHERE Title = ?", new List<object> { spnCopies.Value, title });
    else
        db.Exec("INSERT INTO Basket (Title, Copies, Price) VALUES (?, ?, ?)", new List<object> { title, spnCopies.Value, shown["Price"] });
    ShowBasket();
    app.SetStatus(title + " is in the basket");
}

void btnRemove_Click()
{
    var row = gridBasket.SelectedRow();
    if (row == null || row["Title"] == null) { app.Message("Select a book first."); return; }
    db.Exec("DELETE FROM Basket WHERE Title = ?", new List<object> { row["Title"] });
    ShowBasket();
}

double Sum() { return Convert.ToDouble(db.Scalar("SELECT IFNULL(SUM(Copies * Price), 0) FROM Basket")); }

void CheckoutDialog_Opened(object data)
{
    lblSum.Text = string.Format("Copies: {0}, total $ {1:N2}", db.Scalar("SELECT SUM(Copies) FROM Basket"), Sum());
    lblOrderError.Text = "";
}

void btnCheckoutDialogOK_Click()
{
    if (txtBuyer.Text != "" && txtAddress.Text != "") return;
    lblOrderError.Text = "Where shall the books go?";
    app.KeepOpen();      // the dialog waits for the address
}

void btnCheckout_Click()
{
    if (app.OpenDialog("CheckoutDialog") != "ok") return;
    double total = Sum() + (chkGift.Checked ? 2.5 : 0);
    db.Begin();
    db.Exec("INSERT INTO Orders (Ordered, Name, Address, Books, Total) SELECT ?, ?, ?, SUM(Copies), ? FROM Basket", new List<object> { app.Today(), txtBuyer.Text, txtAddress.Text, total });
    db.Exec("UPDATE Books SET Stock = MAX(0, Stock - IFNULL((SELECT Copies FROM Basket WHERE Basket.Title = Books.Title), 0))");
    db.Exec("DELETE FROM Basket");
    db.Commit();
    ShowBasket();
    app.ShowForm("Orders");
}
'''
    write("book_shop", "Book Shop", [home, every, new, cheap, book, basket, orders, about, checkout], [module("Pages", "javascript", js), module("Basket_Code", "csharp", cs)], {
        "Books": (["Title TEXT", "Author TEXT", "Category TEXT", "Price REAL", "Rating REAL", "New INTEGER", "Stock INTEGER", "About TEXT"], books),
        "Basket": (["Title TEXT", "Copies INTEGER", "Price REAL"], []),
        "Orders": (["Ordered DATE", "Name TEXT", "Address TEXT", "Books INTEGER", "Total REAL"], [])}, navigation="menu", history=True, colour=accent)


# =================================================================== Window Gallery
def window_gallery():
    accent = "#4F46E5"
    langs = [("JavaScript", "javascript", "Js"), ("Python", "python", "Python"), ("VBA", "vba", "Vba"), ("C#", "csharp", "Cs"), ("Java", "java", "Java"), ("C++", "cpp", "Cpp"), ("R", "r", "R")]
    buttons = [W("Button", "btn" + key, 44 + (i % 2) * 210, 176 + (i // 2) * 48, 200, 38, text="Open from " + label, variant="secondary", accent=accent, toolTip="Code: module " + key + "_Code")
               for i, (label, _, key) in enumerate(langs)]
    start = form("Start", "Start", [
        W("AppBar", "barStart", 0, 0, 1000, 64, title="Window Gallery", subtitle="Pages, windows and pop-up dialogs, from code and without code", icon="app-window", actions=[], accent=accent),
        W("Card", "cardCode", 24, 84, 460, 300, title="The same dialog from seven languages", subtitle="Each button has its handler in its own module", icon="languages", accent=accent)] + buttons + [
        W("Card", "cardNoCode", 508, 84, 468, 300, title="Without any code", subtitle="Only the properties action and actionArg of the button", icon="square-check", accent="#059669"),
        W("Button", "btnShowDialog", 528, 176, 206, 38, text="Pop-up dialog", variant="secondary", accent="#059669", action="showForm", actionArg="NameDialog", icon="message-square"),
        W("Button", "btnShowWindow", 746, 176, 206, 38, text="Second window", variant="secondary", accent="#059669", action="showForm", actionArg="NotesWindow", icon="app-window"),
        W("Button", "btnShowPage", 528, 224, 206, 38, text="Another page", variant="secondary", accent="#059669", action="showForm", actionArg="SecondPage", icon="file"),
        W("Button", "btnGoBack", 746, 224, 206, 38, text="Back", variant="secondary", accent="#059669", action="back", icon="arrow-left"),
        W("Label", "lblNoCode", 528, 280, 424, 90, wordWrap=True, textColor=MUTED,
          text="showForm opens the form the way its opensAs property says: page, window or dialog. closeForm closes a dialog, back and forward turn the pages."),
        W("Card", "cardResult", 24, 404, 952, 116, title="No answer yet", subtitle="Open the dialog, type a name and press Enter, or press Esc", icon="message-square", accent=accent),
        W("Alert", "alertHow", 24, 540, 952, 72, title="How it works", variant="info", text="app.openDialog(name, data) opens a dialog, waits, and returns what its button gave: \"ok\", or nothing after Cancel, Esc and the X."),
    ], 1000, 632, icon="house")
    second = form("SecondPage", "Second page", [
        W("AppBar", "barSecond", 0, 0, 1000, 64, title="Second page", subtitle="A page replaces the one before it, like on a website", icon="file", actions=[], accent=accent),
        W("Label", "lblVisits", 24, 90, 952, 40, text="", fontSize=14, textColor=INK),
        W("Button", "btnBackHere", 24, 150, 200, 40, text="Back", variant="primary", accent=accent, action="back", icon="arrow-left"),
    ], 1000, 632, icon="file")
    name = dialog("NameDialog", "Who is there?", [
        W("Label", "lblAsk", 24, 20, 352, 24, text="What is your name?", textColor=INK, bold=True), W("LineEdit", "txtName", 24, 52, 352, 34, placeholder="Your name"),
        W("Label", "lblProblem", 24, 92, 352, 24, text="", textColor="#DC2626"),
        W("Button", "btnMore", 24, 144, 100, 36, text="Help", variant="text", accent=accent, action="showForm", actionArg="HelpDialog")], 400, 200, "OK", accent=accent)
    helping = form("HelpDialog", "Help", [
        W("Label", "lblHelp", 24, 20, 292, 70, wordWrap=True, textColor=INK, text="A dialog may open another dialog on top of it. Close this one first."),
        W("Button", "btnHelpOK", 206, 100, 110, 36, text="Understood", variant="primary", accent=accent, action="closeForm", actionArg="ok")],
        340, 152, opensAs="dialog", resizable=False, acceptButton="btnHelpOK", background="#FFFFFF")
    notes = form("NotesWindow", "Notes", [
        W("TextEdit", "memoNotes", 12, 12, 396, 240, text="This window stays open while you work in the main window.\n\nType something and close it: it asks first, because its closing event calls app.keepOpen()."),
        W("Button", "btnNotesClose", 298, 262, 110, 34, text="Close", variant="outline", accent=accent, action="closeForm", actionArg="")], 420, 308, opensAs="window", icon="notebook-pen", inMenu="yes")

    code = {
        "javascript": r'''
// The dialog itself: its events, once for all languages
function NameDialog_opened(name) { txtName.text = name || ""; lblProblem.text = ""; }
function btnNameDialogOK_clicked() {
    if (txtName.text.trim()) return;
    lblProblem.text = "Please type a name.";
    app.keepOpen();
}
function NameDialog_closed(result) { if (result !== "ok") answer("Cancelled", "The dialog returned nothing"); else answer("Hello " + txtName.text, "The dialog returned \"ok\""); }
function answer(title, text) { cardResult.title = title; cardResult.set("subtitle", text); }

// The window: ask before it closes, when something was typed
var notesBefore = "";
function NotesWindow_opened() { notesBefore = memoNotes.text; }
function NotesWindow_closing() {
    if (memoNotes.text != notesBefore && !app.confirm("Close the notes? They are not saved in this example.")) app.keepOpen();
}

// The page
var visits = 0;
function SecondPage_opened() { visits++; lblVisits.text = "You have opened this page " + visits + (visits == 1 ? " time." : " times.") + " Use Back, or Alt+Left."; }

// Open the dialog from JavaScript
function btnJs_clicked() {
    if (app.openDialog("NameDialog", "Jo from JavaScript") === "ok") answer("Hello " + txtName.text, "Opened from JavaScript");
}
''',
        "python": '''
# Open the dialog from Python
def btnPython_clicked():
    if app.openDialog("NameDialog", "Jo from Python") == "ok":
        cardResult.title = "Hello " + txtName.text
        cardResult.set("subtitle", "Opened from Python")
''',
        "vba": '''
' Open the dialog from VBA
Sub btnVba_Click()
    If app.OpenDialog("NameDialog", "Jo from VBA") = "ok" Then
        cardResult.Title = "Hello " & txtName.Text
        cardResult.Set "subtitle", "Opened from VBA"
    End If
End Sub
''',
        "csharp": '''
// Open the dialog from C#
void btnCs_Click()
{
    if (app.OpenDialog("NameDialog", "Jo from C#") == "ok")
    {
        cardResult.Title = "Hello " + txtName.Text;
        cardResult.Set("subtitle", "Opened from C#");
    }
}
''',
        "java": '''
// Open the dialog from Java
void btnJava_clicked() {
    if ("ok".equals(app.openDialog("NameDialog", "Jo from Java"))) {
        cardResult.setTitle("Hello " + txtName.getText());
        cardResult.set("subtitle", "Opened from Java");
    }
}
''',
        "cpp": '''
// Open the dialog from C++
void btnCpp_clicked() {
    if (app.openDialog("NameDialog", "Jo from C++") == "ok") {
        cardResult.title = "Hello " + txtName.text;
        cardResult.set("subtitle", "Opened from C++");
    }
}
''',
        "r": '''
# Open the dialog from R
btnR_clicked <- function() {
    if (identical(app$openDialog("NameDialog", "Jo from R"), "ok")) {
        cardResult$title <- paste("Hello", txtName$text)
        cardResult$set("subtitle", "Opened from R")
    }
}
'''}
    write("window_gallery", "Window Gallery", [start, second, name, helping, notes], [module(key + "_Code", lang, code[lang]) for _, lang, key in langs],
          {"Notes": (["Note TEXT"], [])}, navigation="sidebar", history=True, colour=accent)


if __name__ == "__main__":
    customer_desk()
    base._ids = itertools.count(1)      # the same ids whichever app is built first
    book_shop()
    base._ids = itertools.count(1)
    window_gallery()
