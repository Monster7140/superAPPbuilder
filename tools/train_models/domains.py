"""Synthetic Excel-like databases for training the specialized models.

Each domain is a small business data set as people keep it in Excel: a few tables with text
categories, names, numbers and dates. make_data.py builds every domain as an SQLite database in the
layout the builder's importer writes (an "_id" column, DATE/INTEGER/REAL/TEXT types), with some of the
mess real sheets have (stray spaces, other capitals, empty cells).

TRAIN domains are used for training. EVAL domains never appear in training: they measure how well a
model does on data it has not seen. The example app's data (examples/sales_manager.db) is not used for
training either, so the app's own AI checks (tests/ai_eval.py, tests/ai_design_eval.py) stay a fair test.
"""
import random
import sqlite3
import datetime

random.seed(20261215)   # the generated names in the domain lists below are the same on every run

FIRST = ["Alice", "Bob", "Chen", "Diana", "Emil", "Fatima", "George", "Hana", "Ivan", "Julia", "Kofi", "Lena", "Marco", "Nadia",
         "Omar", "Priya", "Quinn", "Rosa", "Sven", "Tara", "Umar", "Vera", "Wei", "Xenia", "Yusuf", "Zoe", "Liam", "Mia", "Noah",
         "Olga", "Pablo", "Sara", "Tom", "Uma", "Victor", "Wendy", "Yara", "Aiko", "Bruno", "Carla"]
LAST = ["Smith", "Garcia", "Kim", "Novak", "Okafor", "Rossi", "Schmidt", "Tanaka", "Silva", "Johnson", "Dubois", "Khan", "Lopez",
        "Moreau", "Nguyen", "Petrov", "Quinn", "Reyes", "Sato", "Weber"]
COMPANIES = ["Acme", "Globex", "Initech", "Umbrella", "Hooli", "Stark", "Wayne", "Wonka", "Tyrell", "Cyberdyne", "Soylent", "Vandelay",
             "Pied Piper", "Gringotts", "Monarch", "Oscorp", "Massive", "Aperture", "Black Mesa", "Nakatomi", "Prestige", "Dunder",
             "Kramerica", "Bluth", "Sterling", "Duff", "Krusty", "Virtucon", "Genco", "Zorg"]
CITIES = ["Seattle", "Denver", "Austin", "Boston", "Chicago", "Miami", "Phoenix", "Portland", "Dallas", "Atlanta", "Toronto", "London",
          "Berlin", "Madrid", "Paris", "Rome", "Tokyo", "Sydney", "Dublin", "Oslo"]


def person():
    return "%s %s" % (random.choice(FIRST), random.choice(LAST))


# column kinds: ("cat", [values]) few distinct values; ("name", pool_fn, n) many values; ("int", lo, hi);
# ("real", lo, hi); ("date", "2024-01-01", "2024-12-31"); ("id", start); ("bool",)
def col(name, kind, *args, nulls=0.0):
    return {"name": name, "kind": kind, "args": args, "nulls": nulls}


TRAIN = [
    {"name": "retail", "tables": [
        {"name": "Orders", "rows": 260, "cols": [
            col("Order_No", "id", 5001), col("Order_Date", "date", "2024-01-01", "2024-12-31"),
            col("Territory", "cat", ["North", "South", "East", "West", "Central"]),
            col("Item", "cat", ["Laptop", "Tablet", "Phone", "Headset", "Camera", "Monitor", "Keyboard"]),
            col("Units", "int", 1, 30), col("Price", "real", 15, 1400), col("Revenue", "real", 20, 25000),
            col("Salesperson", "cat", FIRST[:6], nulls=0.03)]},
        {"name": "Stores", "rows": 12, "cols": [
            col("Store", "name", lambda: random.choice(CITIES) + " " + random.choice(["Mall", "Center", "Outlet", "Plaza"]), 12),
            col("Territory", "cat", ["North", "South", "East", "West", "Central"]), col("Opened", "date", "2015-01-01", "2023-12-31"),
            col("Floor_Space", "int", 200, 2500)]}]},
    {"name": "hr", "tables": [
        {"name": "Employees", "rows": 140, "cols": [
            col("Employee", "name", person, 140), col("Department", "cat", ["Sales", "IT", "Finance", "HR", "Operations", "Marketing"]),
            col("Job_Title", "cat", ["Analyst", "Manager", "Engineer", "Assistant", "Director", "Specialist"]),
            col("Hire_Date", "date", "2012-01-01", "2024-11-30"), col("Salary", "int", 32000, 160000),
            col("Bonus", "real", 0, 15000, nulls=0.1), col("Location", "cat", ["Berlin", "Madrid", "Dublin", "Remote"]),
            col("Full_Time", "bool")]},
        {"name": "Absences", "rows": 220, "cols": [
            col("Employee", "name", person, 90), col("Start_Date", "date", "2024-01-01", "2024-12-20"),
            col("Days", "int", 1, 15), col("Reason", "cat", ["Sick", "Vacation", "Training", "Family", "Other"])]}]},
    {"name": "inventory", "tables": [
        {"name": "Stock", "rows": 90, "cols": [
            col("SKU", "name", lambda: "SKU-%04d" % random.randint(1, 9999), 90),
            col("Product_Name", "name", lambda: random.choice(["Bolt", "Nut", "Screw", "Washer", "Hinge", "Bracket", "Clamp", "Rivet"]) + " " + random.choice(["M4", "M6", "M8", "M10", "Large", "Small"]), 40),
            col("Warehouse", "cat", ["Main", "North Hub", "South Hub", "Overflow"]), col("Category", "cat", ["Fasteners", "Hardware", "Tools", "Supplies"]),
            col("Qty_On_Hand", "int", 0, 900), col("Reorder_Level", "int", 20, 200), col("Unit_Cost", "real", 0.05, 45),
            col("Last_Count", "date", "2024-06-01", "2024-12-15")]},
        {"name": "Suppliers", "rows": 15, "cols": [
            col("Supplier", "name", lambda: random.choice(COMPANIES) + " Supply", 15), col("Country", "cat", ["USA", "Germany", "China", "Mexico", "Poland"]),
            col("Lead_Time_Days", "int", 3, 60), col("Rating", "int", 1, 5)]}]},
    {"name": "school", "tables": [
        {"name": "Grades", "rows": 300, "cols": [
            col("Student", "name", person, 80), col("Class", "cat", ["7A", "7B", "8A", "8B", "9A"]),
            col("Subject", "cat", ["Math", "English", "Science", "History", "Art", "Music"]), col("Term", "cat", ["Fall", "Spring", "Summer"]),
            col("Score", "int", 35, 100), col("Exam_Date", "date", "2024-01-10", "2024-12-15"), col("Teacher", "cat", ["Mr. Lee", "Ms. Park", "Mrs. Diaz", "Mr. Brown"])]}]},
    {"name": "clinic", "tables": [
        {"name": "Visits", "rows": 240, "cols": [
            col("Visit_ID", "id", 1), col("Visit_Date", "date", "2024-01-01", "2024-12-31"), col("Patient", "name", person, 120),
            col("Doctor", "cat", ["Dr. Adams", "Dr. Baker", "Dr. Chen", "Dr. Diaz"]), col("Department", "cat", ["Cardiology", "Pediatrics", "Dermatology", "General"]),
            col("Fee", "real", 40, 600), col("Wait_Minutes", "int", 0, 120), col("Insured", "bool")]}]},
    {"name": "projects", "tables": [
        {"name": "Tasks", "rows": 180, "cols": [
            col("Task", "name", lambda: random.choice(["Design", "Build", "Test", "Review", "Deploy", "Document", "Plan"]) + " " + random.choice(["API", "UI", "Report", "Database", "Login", "Import", "Dashboard"]), 49),
            col("Project", "cat", ["Apollo", "Borealis", "Cosmos", "Delta"]), col("Owner", "cat", FIRST[6:12]),
            col("Status", "cat", ["Open", "In Progress", "Done", "Blocked"]), col("Priority", "cat", ["High", "Medium", "Low"]),
            col("Due_Date", "date", "2024-02-01", "2025-03-31"), col("Hours_Estimated", "real", 1, 80), col("Hours_Spent", "real", 0, 120)]}]},
    {"name": "expenses", "tables": [
        {"name": "Expenses", "rows": 210, "cols": [
            col("Expense_Date", "date", "2024-01-01", "2024-12-31"), col("Employee", "cat", [person() for _ in range(8)]),
            col("Expense_Type", "cat", ["Travel", "Meals", "Hotel", "Software", "Office", "Training"]),
            col("Amount", "real", 5, 2400), col("Approved", "cat", ["Yes", "No", "Pending"]), col("Cost_Center", "cat", ["CC100", "CC200", "CC300"])]},
        {"name": "Budgets", "rows": 6, "cols": [
            col("Expense_Type", "cat", ["Travel", "Meals", "Hotel", "Software", "Office", "Training"]), col("Annual_Budget", "int", 5000, 60000)]}]},
    {"name": "support", "tables": [
        {"name": "Tickets", "rows": 280, "cols": [
            col("Ticket_ID", "id", 9000), col("Opened", "date", "2024-01-01", "2024-12-31"), col("Customer", "name", lambda: random.choice(COMPANIES), 30),
            col("Channel", "cat", ["Email", "Phone", "Chat", "Web"]), col("Issue_Type", "cat", ["Billing", "Bug", "Access", "Question", "Feature"]),
            col("Agent", "cat", FIRST[12:18]), col("Resolution_Hours", "real", 0.2, 96), col("Satisfaction", "int", 1, 5, nulls=0.15),
            col("Status", "cat", ["Open", "Closed", "Escalated"])]}]},
    {"name": "realestate", "tables": [
        {"name": "Listings", "rows": 150, "cols": [
            col("Listing_ID", "id", 100), col("City", "cat", CITIES[:6]), col("Property_Type", "cat", ["House", "Apartment", "Condo", "Townhouse"]),
            col("Bedrooms", "int", 1, 6), col("Square_Feet", "int", 450, 4200), col("List_Price", "int", 120000, 1900000),
            col("Listed_On", "date", "2023-06-01", "2024-12-01"), col("Agent", "cat", [person() for _ in range(6)]), col("Sold", "bool")]}]},
    {"name": "fleet", "tables": [
        {"name": "Trips", "rows": 230, "cols": [
            col("Trip_Date", "date", "2024-01-01", "2024-12-31"), col("Vehicle", "cat", ["Van 1", "Van 2", "Truck A", "Truck B", "Car 7"]),
            col("Driver", "cat", FIRST[18:24]), col("Route", "cat", ["City Loop", "Airport", "Harbor", "Industrial Park", "Suburbs"]),
            col("Kilometers", "real", 5, 650), col("Fuel_Liters", "real", 1, 140), col("Deliveries", "int", 0, 40)]},
        {"name": "Vehicles", "rows": 5, "cols": [
            col("Vehicle", "cat", ["Van 1", "Van 2", "Truck A", "Truck B", "Car 7"]), col("Model_Year", "int", 2012, 2024),
            col("Purchase_Price", "int", 18000, 95000)]}]},
    {"name": "restaurant", "tables": [
        {"name": "Bills", "rows": 320, "cols": [
            col("Bill_Date", "date", "2024-01-01", "2024-12-31"), col("Table_No", "int", 1, 24), col("Waiter", "cat", FIRST[24:29]),
            col("Shift", "cat", ["Lunch", "Dinner", "Brunch"]), col("Guests", "int", 1, 10), col("Total", "real", 8, 640), col("Tip", "real", 0, 90),
            col("Payment", "cat", ["Cash", "Card", "Voucher"])]}]},
    {"name": "library", "tables": [
        {"name": "Loans", "rows": 260, "cols": [
            col("Book_Title", "name", lambda: random.choice(["The", "A", "Our", "Silent", "Last", "Hidden"]) + " " + random.choice(["River", "Garden", "Empire", "Code", "Winter", "Journey", "Star"]), 42),
            col("Genre", "cat", ["Fiction", "Science", "History", "Children", "Biography"]), col("Member", "name", person, 70),
            col("Loan_Date", "date", "2024-01-01", "2024-12-15"), col("Days_Kept", "int", 1, 45), col("Late_Fee", "real", 0, 25),
            col("Branch", "cat", ["Central", "Eastside", "Riverside"])]}]},
    {"name": "gym", "tables": [
        {"name": "Members", "rows": 170, "cols": [
            col("Member", "name", person, 170), col("Plan", "cat", ["Basic", "Plus", "Premium", "Student"]), col("Join_Date", "date", "2021-01-01", "2024-12-01"),
            col("Monthly_Fee", "real", 15, 89), col("Visits_Per_Month", "int", 0, 28), col("Age", "int", 16, 78), col("Active", "bool")]}]},
    {"name": "energy", "tables": [
        {"name": "Meter_Readings", "rows": 300, "cols": [
            col("Reading_Date", "date", "2023-01-01", "2024-12-31"), col("Site", "cat", ["Plant A", "Plant B", "Office", "Warehouse"]),
            col("Meter_Type", "cat", ["Electricity", "Gas", "Water"]), col("Consumption", "real", 10, 9000), col("Cost", "real", 2, 4200),
            col("Peak_Load_kW", "real", 1, 800)]}]},
    {"name": "marketing", "tables": [
        {"name": "Campaigns", "rows": 120, "cols": [
            col("Campaign", "name", lambda: random.choice(["Spring", "Summer", "Autumn", "Winter", "Launch", "Promo"]) + " " + random.choice(["Blast", "Push", "Sale", "Drive", "Boost"]), 30),
            col("Channel", "cat", ["Email", "Social", "Search", "Display", "Radio"]), col("Start_Date", "date", "2024-01-01", "2024-12-01"),
            col("Budget", "int", 500, 50000), col("Clicks", "int", 0, 90000), col("Conversions", "int", 0, 3000), col("Region", "cat", ["EMEA", "APAC", "Americas"])]}]},
    {"name": "invoices", "tables": [
        {"name": "Invoices", "rows": 220, "cols": [
            col("Invoice_No", "id", 24001), col("Client", "cat", COMPANIES[:9]), col("Issue_Date", "date", "2024-01-01", "2024-12-31"),
            col("Due_Date", "date", "2024-01-15", "2025-01-31"), col("Net_Amount", "real", 100, 48000), col("VAT", "real", 10, 9000),
            col("Paid", "cat", ["Paid", "Unpaid", "Overdue"]), col("Currency", "cat", ["USD", "EUR", "GBP"])]},
        {"name": "Clients", "rows": 9, "cols": [
            col("Client", "cat", COMPANIES[:9]), col("Industry", "cat", ["Retail", "Tech", "Health", "Energy"]), col("Credit_Limit", "int", 5000, 90000),
            col("Country", "cat", ["USA", "UK", "France", "Germany"])]}]},
    {"name": "shipping", "tables": [
        {"name": "Shipments", "rows": 250, "cols": [
            col("Shipment_ID", "id", 70000), col("Ship_Date", "date", "2024-01-01", "2024-12-31"), col("Carrier", "cat", ["DHL", "UPS", "FedEx", "Local Post"]),
            col("Destination", "cat", ["Germany", "France", "Spain", "Italy", "Poland", "Netherlands"]), col("Weight_Kg", "real", 0.2, 900),
            col("Shipping_Cost", "real", 4, 1800), col("Delivered_Days", "int", 1, 21), col("On_Time", "cat", ["Yes", "No"])]}]},
    {"name": "events", "tables": [
        {"name": "Registrations", "rows": 260, "cols": [
            col("Attendee", "name", person, 200), col("Event", "cat", ["Tech Summit", "Data Day", "Cloud Expo", "AI Forum"]),
            col("Ticket_Type", "cat", ["Standard", "VIP", "Student", "Speaker"]), col("Registered_On", "date", "2024-02-01", "2024-11-30"),
            col("Price_Paid", "real", 0, 1200), col("Company", "name", lambda: random.choice(COMPANIES), 25), col("Checked_In", "bool")]}]},
    {"name": "hotel", "tables": [
        {"name": "Bookings", "rows": 280, "cols": [
            col("Booking_ID", "id", 300), col("Guest", "name", person, 220), col("Room_Type", "cat", ["Single", "Double", "Suite", "Family"]),
            col("Check_In", "date", "2024-01-01", "2024-12-25"), col("Nights", "int", 1, 14), col("Rate", "real", 59, 690),
            col("Source", "cat", ["Website", "Agency", "Phone", "Walk-in"]), col("Cancelled", "bool")]}]},
    {"name": "manufacturing", "tables": [
        {"name": "Production", "rows": 300, "cols": [
            col("Run_Date", "date", "2024-01-01", "2024-12-31"), col("Line", "cat", ["Line 1", "Line 2", "Line 3"]),
            col("Product", "cat", ["Gear", "Shaft", "Housing", "Valve", "Pump"]), col("Shift", "cat", ["Early", "Late", "Night"]),
            col("Units_Made", "int", 50, 1500), col("Defects", "int", 0, 60), col("Downtime_Min", "int", 0, 240), col("Supervisor", "cat", FIRST[28:33])]}]},
    {"name": "web", "tables": [
        {"name": "Traffic", "rows": 300, "cols": [
            col("Day", "date", "2024-01-01", "2024-12-31"), col("Page", "cat", ["Home", "Pricing", "Blog", "Docs", "Signup", "Contact"]),
            col("Source", "cat", ["Google", "Direct", "Newsletter", "LinkedIn", "Ads"]), col("Visits", "int", 10, 9000), col("Signups", "int", 0, 300),
            col("Bounce_Rate", "real", 0.1, 0.95), col("Device", "cat", ["Desktop", "Mobile", "Tablet"])]}]},
    {"name": "donations", "tables": [
        {"name": "Donations", "rows": 230, "cols": [
            col("Donor", "name", person, 140), col("Gift_Date", "date", "2023-01-01", "2024-12-31"), col("Gift_Amount", "real", 5, 25000),
            col("Fund", "cat", ["General", "Scholarships", "Building", "Research"]), col("Method", "cat", ["Online", "Check", "Cash", "Bank Transfer"]),
            col("Donor_Type", "cat", ["Individual", "Company", "Foundation"]), col("Recurring", "bool")]}]},
    {"name": "it_assets", "tables": [
        {"name": "Assets", "rows": 160, "cols": [
            col("Asset_Tag", "name", lambda: "IT-%05d" % random.randint(1, 99999), 160), col("Asset_Type", "cat", ["Laptop", "Desktop", "Monitor", "Printer", "Phone"]),
            col("Brand", "cat", ["Dell", "HP", "Lenovo", "Apple", "Samsung"]), col("Assigned_To", "name", person, 110, nulls=0.12),
            col("Purchase_Date", "date", "2019-01-01", "2024-12-01"), col("Purchase_Cost", "real", 90, 3200), col("Condition", "cat", ["New", "Good", "Fair", "Broken"]),
            col("Office", "cat", ["HQ", "Branch 1", "Branch 2"])]}]},
    {"name": "farm", "tables": [
        {"name": "Harvest", "rows": 200, "cols": [
            col("Field", "cat", ["North Field", "South Field", "River Plot", "Hill Plot", "Orchard"]), col("Crop", "cat", ["Wheat", "Corn", "Barley", "Apples", "Potatoes"]),
            col("Harvest_Date", "date", "2022-06-01", "2024-10-31"), col("Yield_Tons", "real", 0.5, 95), col("Hectares", "real", 1, 40),
            col("Price_Per_Ton", "real", 120, 900), col("Worker", "cat", FIRST[30:36])]}]},
    {"name": "callcenter", "tables": [
        {"name": "Calls", "rows": 300, "cols": [
            col("Call_Date", "date", "2024-01-01", "2024-12-31"), col("Agent", "cat", [person() for _ in range(7)]), col("Queue", "cat", ["Sales", "Support", "Billing", "Retention"]),
            col("Duration_Sec", "int", 20, 2400), col("Outcome", "cat", ["Resolved", "Callback", "Transferred", "Dropped"]), col("Hold_Sec", "int", 0, 600),
            col("CSAT", "int", 1, 5, nulls=0.2)]}]},
    {"name": "survey", "tables": [
        {"name": "Responses", "rows": 240, "cols": [
            col("Respondent", "id", 1), col("Submitted", "date", "2024-03-01", "2024-11-30"), col("Age_Group", "cat", ["18-24", "25-34", "35-44", "45-54", "55+"]),
            col("Country", "cat", ["USA", "Canada", "UK", "Australia"]), col("Product_Used", "cat", ["Basic App", "Pro App", "Web Only"]),
            col("Satisfaction_Score", "int", 1, 10), col("Would_Recommend", "cat", ["Yes", "No", "Maybe"]), col("Comment", "name", lambda: random.choice(["Great", "OK", "Too slow", "Love it", "Needs dark mode", "Expensive", ""]), 7)]}]},
    {"name": "construction", "tables": [
        {"name": "Site_Costs", "rows": 220, "cols": [
            col("Site", "cat", ["Harbor Tower", "Mill Lofts", "Oak School", "Bridge 9"]), col("Cost_Type", "cat", ["Labor", "Materials", "Equipment", "Permits", "Subcontract"]),
            col("Vendor", "name", lambda: random.choice(COMPANIES) + " " + random.choice(["Build", "Steel", "Concrete", "Rental"]), 30),
            col("Posted_On", "date", "2024-01-01", "2024-12-31"), col("Cost", "real", 50, 120000), col("Approved_By", "cat", ["Ana", "Ben", "Cleo"]), col("Phase", "cat", ["Foundation", "Frame", "Finish"])]},
        {"name": "Site_Budgets", "rows": 4, "cols": [
            col("Site", "cat", ["Harbor Tower", "Mill Lofts", "Oak School", "Bridge 9"]), col("Budget", "int", 500000, 9000000), col("Manager", "cat", ["Ana", "Ben", "Cleo", "Dev"])]}]},
    {"name": "payroll", "tables": [
        {"name": "Payroll", "rows": 260, "cols": [
            col("Pay_Date", "date", "2024-01-31", "2024-12-31"), col("Staff", "cat", [person() for _ in range(10)]), col("Team", "cat", ["Kitchen", "Floor", "Bar", "Office"]),
            col("Hours", "real", 10, 190), col("Hourly_Rate", "real", 12, 45), col("Gross_Pay", "real", 150, 8000), col("Overtime_Hours", "real", 0, 30)]}]},
    {"name": "crm", "tables": [
        {"name": "Deals", "rows": 200, "cols": [
            col("Deal", "name", lambda: random.choice(COMPANIES) + " " + random.choice(["Renewal", "Upgrade", "Pilot", "Expansion"]), 80),
            col("Stage", "cat", ["Lead", "Qualified", "Proposal", "Won", "Lost"]), col("Owner", "cat", FIRST[33:39]),
            col("Deal_Value", "int", 1000, 400000), col("Close_Date", "date", "2024-01-01", "2025-06-30"), col("Probability", "int", 0, 100),
            col("Industry", "cat", ["Retail", "Finance", "Health", "Education", "Government"])]},
        {"name": "Contacts", "rows": 120, "cols": [
            col("Contact", "name", person, 120), col("Company", "name", lambda: random.choice(COMPANIES), 30), col("City", "cat", CITIES[6:14]),
            col("Email_Opt_In", "bool"), col("Last_Contacted", "date", "2024-01-01", "2024-12-15")]}]},
    {"name": "pharmacy", "tables": [
        {"name": "Prescriptions", "rows": 240, "cols": [
            col("Rx_Date", "date", "2024-01-01", "2024-12-31"), col("Medicine", "cat", ["Amoxicillin", "Ibuprofen", "Metformin", "Lisinopril", "Atorvastatin", "Omeprazole"]),
            col("Pharmacist", "cat", ["J. Ortiz", "K. Brandt", "L. Moore"]), col("Quantity", "int", 1, 120), col("Co_Pay", "real", 0, 60), col("Retail_Price", "real", 3, 400),
            col("Insurance", "cat", ["Public", "Private", "None"])]}]},
]

EVAL = [
    {"name": "bakery", "tables": [
        {"name": "Bakery_Sales", "rows": 220, "cols": [
            col("Sale_Date", "date", "2024-01-01", "2024-12-31"), col("Branch", "cat", ["Old Town", "Station", "Market Square"]),
            col("Pastry", "cat", ["Croissant", "Bagel", "Muffin", "Baguette", "Cinnamon Roll", "Pretzel"]), col("Pieces", "int", 1, 60),
            col("Piece_Price", "real", 0.8, 4.5), col("Takings", "real", 1, 250), col("Cashier", "cat", ["Mona", "Raj", "Elif", "Ken"], nulls=0.04)]},
        {"name": "Bakers", "rows": 6, "cols": [
            col("Baker", "name", person, 6), col("Branch", "cat", ["Old Town", "Station", "Market Square"]), col("Weekly_Hours", "int", 20, 45)]}]},
    {"name": "vet", "tables": [
        {"name": "Appointments", "rows": 200, "cols": [
            col("Appointment_Date", "date", "2024-01-01", "2024-12-31"), col("Pet_Name", "name", lambda: random.choice(["Rex", "Luna", "Milo", "Bella", "Coco", "Max", "Nala", "Simba"]), 8),
            col("Species", "cat", ["Dog", "Cat", "Rabbit", "Bird"]), col("Vet", "cat", ["Dr. Holm", "Dr. Ruiz", "Dr. Ito"]),
            col("Treatment", "cat", ["Vaccine", "Checkup", "Surgery", "Dental"]), col("Charge", "real", 25, 1500), col("Owner_City", "cat", ["Leeds", "York", "Hull"])]}]},
    {"name": "cinema", "tables": [
        {"name": "Screenings", "rows": 240, "cols": [
            col("Show_Date", "date", "2024-01-01", "2024-12-31"), col("Film", "cat", ["Star Quest", "Night Train", "Ocean Deep", "Lost Valley", "Robot Pals"]),
            col("Hall", "cat", ["Hall 1", "Hall 2", "IMAX"]), col("Tickets_Sold", "int", 0, 320), col("Ticket_Revenue", "real", 0, 4800), col("Snack_Revenue", "real", 0, 1900)]}]},
    {"name": "bikeshare", "tables": [
        {"name": "Rides", "rows": 300, "cols": [
            col("Ride_Date", "date", "2024-03-01", "2024-11-30"), col("Start_Station", "cat", ["Central Park", "Harbor", "University", "Old Mill", "Stadium"]),
            col("Bike_Type", "cat", ["Classic", "Electric"]), col("Minutes", "int", 2, 180), col("Fare", "real", 1, 30), col("Rider_Type", "cat", ["Member", "Casual"])]}]},
]

# Words for questions and requests, per domain-free role
NOUNS = {"Orders": "orders", "Employees": "employees", "Absences": "absences", "Stock": "stock items", "Suppliers": "suppliers",
         "Grades": "grades", "Visits": "visits", "Tasks": "tasks", "Expenses": "expenses", "Budgets": "budgets", "Tickets": "tickets",
         "Listings": "listings", "Trips": "trips", "Vehicles": "vehicles", "Bills": "bills", "Loans": "loans", "Members": "members",
         "Meter_Readings": "readings", "Campaigns": "campaigns", "Invoices": "invoices", "Clients": "clients", "Shipments": "shipments",
         "Registrations": "registrations", "Bookings": "bookings", "Production": "production runs", "Traffic": "traffic rows",
         "Donations": "donations", "Assets": "assets", "Harvest": "harvests", "Calls": "calls", "Responses": "responses",
         "Site_Costs": "cost entries", "Site_Budgets": "site budgets", "Payroll": "pay slips", "Deals": "deals", "Contacts": "contacts",
         "Prescriptions": "prescriptions", "Stores": "stores", "Bakery_Sales": "sales", "Bakers": "bakers", "Appointments": "appointments",
         "Screenings": "screenings", "Rides": "rides"}


def rand_date(a, b):
    d0 = datetime.date.fromisoformat(a)
    d1 = datetime.date.fromisoformat(b)
    return (d0 + datetime.timedelta(days=random.randint(0, (d1 - d0).days))).isoformat()


def build(domain, path, seed):
    """Writes the domain as an SQLite file like the builder's importer does. Returns the table specs."""
    random.seed(seed)
    db = sqlite3.connect(path)
    db.execute("CREATE TABLE IF NOT EXISTS _sgab_sources (table_name TEXT PRIMARY KEY, file TEXT, sheet TEXT, header_row INTEGER, rows INTEGER, imported_at TEXT)")
    workbook = domain["name"] + "_data.xlsx"
    for t in domain["tables"]:
        types = []
        for c in t["cols"]:
            k = c["kind"]
            types.append({"id": "INTEGER", "int": "INTEGER", "bool": "INTEGER", "real": "REAL", "date": "DATE"}.get(k, "TEXT"))
        db.execute('CREATE TABLE "%s" ("_id" INTEGER PRIMARY KEY AUTOINCREMENT, %s)' % (
            t["name"], ", ".join('"%s" %s' % (c["name"], ty) for c, ty in zip(t["cols"], types))))
        pools = {}
        for c in t["cols"]:
            if c["kind"] == "name":
                fn, n = c["args"][0], c["args"][1]
                pool = []
                for _ in range(n * 4):
                    v = fn()
                    if v not in pool:
                        pool.append(v)
                    if len(pool) >= n:
                        break
                pools[c["name"]] = pool
        messy = random.random() < 0.5
        rows = []
        for i in range(t["rows"]):
            row = []
            for c in t["cols"]:
                k, a = c["kind"], c["args"]
                if c["nulls"] and random.random() < c["nulls"]:
                    row.append(None)
                    continue
                if k == "id":
                    v = a[0] + i
                elif k == "cat":
                    vals = a[0]
                    # uneven shares, like real data
                    w = [1.0 + (len(vals) - j) * 0.35 for j in range(len(vals))]
                    v = random.choices(vals, weights=w)[0] if t["rows"] > len(vals) else vals[i % len(vals)]
                    if messy and random.random() < 0.015:
                        v = random.choice([v.lower(), v + " ", v.upper()])
                elif k == "name":
                    pool = pools[c["name"]]
                    v = pool[i % len(pool)] if t["rows"] <= len(pool) else random.choice(pool)
                elif k == "int":
                    v = random.randint(a[0], a[1])
                elif k == "real":
                    v = round(random.uniform(a[0], a[1]), 2)
                elif k == "date":
                    v = rand_date(a[0], a[1])
                elif k == "bool":
                    v = 1 if random.random() < 0.7 else 0
                row.append(v)
            rows.append(row)
        db.executemany('INSERT INTO "%s" (%s) VALUES (%s)' % (t["name"], ", ".join('"%s"' % c["name"] for c in t["cols"]),
                                                              ", ".join("?" * len(t["cols"]))), rows)
        if random.random() < 0.8:
            db.execute("INSERT INTO _sgab_sources VALUES (?,?,?,?,?,?)", (t["name"], workbook, t["name"].replace("_", " "), 1, t["rows"], "2024-12-01"))
    db.commit()
    db.close()
    return domain["tables"]
