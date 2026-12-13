#pragma once
#include "project.h"

// Two-way "layout code" for a form: the designer's form is shown as editable JavaScript,
// and edited code (including loops, variables and calculations) is turned back into the form.
//
//   form({ title: "Dashboard", width: 1180, height: 760 });
//   add("Button", "btnSave", 24, 16, 120, 32, { text: "Save", bold: true });
//   for (var i = 0; i < 3; i++) add("KpiCard", "kpi" + i, 24 + i * 200, 80, 180, 90, { title: "KPI " + i });
namespace FormCode {

QString generate(const FormModel &form);
// Replaces form's settings and widgets with what the code describes. Widgets keep their id
// when their name is unchanged, so selections, undo and bindings stay stable.
bool apply(const QString &code, FormModel &form, QString *error = 0, int *errorLine = 0);

} // namespace FormCode
