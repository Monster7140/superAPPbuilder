# The parts of the build and their order (used by superappbuilder.pro and no-llm-edition/no-llm-edition.pro).
# SGAB_PARTS_DIR: the folder that holds the part folders (core, ide, builder, ...).
TEMPLATE = subdirs
SUBDIRS = core ide player launcher app
core.subdir = $$SGAB_PARTS_DIR/core
ide.subdir = $$SGAB_PARTS_DIR/ide
ide.depends = core
player.subdir = $$SGAB_PARTS_DIR/player
player.depends = core
launcher.subdir = $$SGAB_PARTS_DIR/launcher
app.subdir = $$SGAB_PARTS_DIR/app   # the builder (folder not named build*: .gitignore)
app.depends = ide player launcher

# the test programs (qmake CONFIG+=sgab_no_tests leaves them out; run them with "make check")
!sgab_no_tests {
    SGAB_SUITES = main ai auth windows tables qr ide aidesigner $$SGAB_EXTRA_SUITES
    for(t, SGAB_SUITES) {
        name = test_$$t
        SUBDIRS += $$name
        $${name}.subdir = $$SGAB_PARTS_DIR/tests/$$t
        $${name}.depends = core
        contains(t, ide|aidesigner): $${name}.depends += ide
    }
}
