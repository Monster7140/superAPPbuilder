#!/usr/bin/env python3
"""Builds examples/sales_manager_secure.sgab (+ its .db) from the Sales Manager example:
the same app behind a sign-in screen with sign-up, face and fingerprint sign-in (LLM edition),
roles per form, a user menu and a Users form.

    python3 tools/make_secure_example.py path/to/SuperGUIAppBuilder

Demo accounts (passwords are stored only as salted PBKDF2-SHA256 hashes in the .db):
    admin   / Admin-2024!    administrator: every form, manages users
    demo    / Demo-2024!     user: every form except Sheets and Users
    viewer  / Viewer-2024!   viewer: dashboards and reports only (no record editor)
"""
import json
import os
import shutil
import subprocess
import sys
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
EX = os.path.join(HERE, "..", "examples")
SRC = os.path.join(EX, "sales_manager.sgab")
OUT = os.path.join(EX, "sales_manager_secure.sgab")
DB_SRC = os.path.join(EX, "sales_manager.db")
DB_OUT = os.path.join(EX, "sales_manager_secure.db")

ACCOUNTS = [
    ("admin", "Admin-2024!", "admin", "Alex Morgan"),
    ("demo", "Demo-2024!", "user", "Sam Lee"),
    ("viewer", "Viewer-2024!", "viewer", "Kim Novak"),
]


def wid():
    return uuid.uuid4().hex[:12]


def widget(type_, name, x, y, w, h, **props):
    return {"id": wid(), "type": type_, "name": name, "x": x, "y": y, "w": w, "h": h, "props": props}


def main():
    builder = sys.argv[1] if len(sys.argv) > 1 else None
    p = json.load(open(SRC, encoding="utf-8"))
    p["name"] = "Sales Manager (secure)"
    p["database"] = "sales_manager_secure.db"
    p["login"] = {"required": True, "form": "Login", "minPasswordLength": 8, "allowSignUp": True,
                  "signUpRole": "viewer", "autoSignOutMinutes": 30}
    forms = {f["name"]: f for f in p["forms"]}

    # roles per form: viewers only look; Sheets and Users are for administrators
    forms["Editor"]["roles"] = "admin, user"
    forms["Sheets"]["roles"] = "admin"

    # Dashboard header: make room for the user menu at the top right
    dash = forms["Dashboard"]
    xs = {"btnImport": 404, "btnExport": 562, "btnReport": 720}
    for w in dash["widgets"]:
        if w["name"] in xs:
            w["x"] = xs[w["name"]]
    dash["widgets"].append(widget("UserMenu", "userMenu", 886, 9, 286, 46, showRole=True, showChangePassword=True,
                                  accent="#2F6BED"))

    login = {"name": "Login", "title": "Sign in", "width": 1180, "height": 760, "background": "#EEF2F7", "widgets": [
        widget("Icon", "icoBrand", 506, 24, 40, 40, icon="chart-column", accent="#2F6BED", tile="soft"),
        widget("Label", "lblBrand", 552, 26, 300, 36, text="Sales Manager", fontSize=18, bold=True, textColor="#0F172A"),
        widget("LoginPanel", "loginPanel", 400, 88, 380, 520, title="Welcome back",
               subtitle="Sign in to see the sales data.", buttonText="Sign in", accent="#2F6BED", icon="lock",
               rememberUser=True, showPasswordToggle=True, faceSignIn=True, fingerprintSignIn=True),
        widget("Label", "lblDemo", 330, 632, 520, 44,
               text="Demo accounts: admin / Admin-2024!  (administrator)   demo / Demo-2024!  (user)   viewer / Viewer-2024!  (viewer)",
               alignment="center", wordWrap=True, textColor="#64748B"),
        widget("Label", "lblSecure", 330, 682, 520, 56, wordWrap=True,
               text="Create an account, then set up your face or fingerprint to sign in without typing. Everything stays on this PC: "
                    "no picture is saved, and passwords are kept only as salted hashes.",
               alignment="center", textColor="#94A3B8"),
    ]}
    users = {"name": "Users", "title": "Users", "width": 1180, "height": 760, "background": "#F4F6FA", "roles": "admin", "widgets": [
        widget("Panel", "pnlUsersHeader", 0, 0, 1180, 64, frame="flat", radius=0, background="#0F766E"),
        widget("Label", "lblUsersTitle", 24, 12, 600, 40, text="Users and sign-in", fontSize=16, bold=True, textColor="#FFFFFF"),
        widget("UserMenu", "userMenuUsers", 886, 9, 286, 46),
        widget("Label", "lblUsersHint", 24, 80, 1132, 24,
               text="Only administrators see this form. Add people, reset passwords, change roles (admin, user, viewer), "
                    "disable or unlock accounts. Roles decide which forms each person can open.",
               wordWrap=True, textColor="#475569"),
        widget("UserManager", "userManager", 24, 116, 1132, 620, title="Accounts", roles=["admin", "user", "viewer"], showHistory=True),
    ]}
    p["forms"].insert(0, login)
    p["forms"].append(users)
    p["startForm"] = "Dashboard"
    p["scripts"].append({"name": "Security", "language": "javascript", "code": (
        "// Sign-in events of the whole app. auth.user, auth.role, auth.fullName, auth.isAdmin tell who is signed in.\n"
        "function app_login(user, role) {\n"
        "    print(\"Signed in: \" + auth.fullName + \" (\" + role + \")\");\n"
        "    app.setStatus(\"Welcome, \" + auth.fullName + \"! You are signed in as \" + role + \".\");\n"
        "}\n"
        "\n"
        "function app_logout(user) {\n"
        "    print(user + \" signed out\");\n"
        "}\n"
        "\n"
        "function loginPanel_failed(user, message) {\n"
        "    print(\"Sign-in refused for \" + user + \": \" + message);\n"
        "}\n")})
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(p, f, indent=4, ensure_ascii=False)
        f.write("\n")

    shutil.copyfile(DB_SRC, DB_OUT)
    if builder:
        env = dict(os.environ, QT_QPA_PLATFORM="offscreen")
        for user, password, role, full in ACCOUNTS:
            subprocess.run([builder, "--add-user", OUT, user, password, role, full], check=True, env=env)
    print("wrote", OUT, "and", DB_OUT)


if __name__ == "__main__":
    main()
