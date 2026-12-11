// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_dialog.hpp"

#if !defined(_WIN32) && !defined(__APPLE__)

#include <gtk/gtk.h>

#include <fstream>

namespace webui {

namespace {

bool ensureGtk() {
  static const bool ready = gtk_init_check(nullptr, nullptr) != FALSE;
  return ready;
}

const char* titleFor(FileKind kind, bool save) {
  if (kind == FileKind::Batch)
    return save ? "Сохранить batch-профиль" : "Открыть batch-профиль";
  return save ? "Сохранить JSON измерений" : "Открыть JSON измерений";
}

void addFilters(GtkWidget* dialog, FileKind kind) {
  GtkFileFilter* filter = gtk_file_filter_new();
  gtk_file_filter_set_name(filter, kind == FileKind::Batch
                                       ? "Batch profiles (*.txt)"
                                       : "JSON (*.json)");
  gtk_file_filter_add_pattern(filter, kind == FileKind::Batch ? "*.txt" : "*.json");
  gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
  gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(dialog), filter);

  GtkFileFilter* all = gtk_file_filter_new();
  gtk_file_filter_set_name(all, "Все файлы");
  gtk_file_filter_add_pattern(all, "*");
  gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), all);
}

bool writeText(const std::string& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  return static_cast<bool>(out);
}

std::optional<std::string> runDialog(GtkWidget* dialog, bool save,
                                     const std::string& text) {
  std::optional<std::string> result;
  if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
    gchar* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
    if (filename != nullptr) {
      if (!save || writeText(filename, text)) result = std::string(filename);
      g_free(filename);
    }
  }
  gtk_widget_destroy(dialog);
  return result;
}

}  // namespace

std::optional<std::string> openFileDialog(FileKind kind) {
  if (!ensureGtk()) return std::nullopt;
  GtkWidget* dialog = gtk_file_chooser_dialog_new(
      titleFor(kind, false), nullptr, GTK_FILE_CHOOSER_ACTION_OPEN,
      "Отмена", GTK_RESPONSE_CANCEL, "Открыть", GTK_RESPONSE_ACCEPT, nullptr);
  addFilters(dialog, kind);
  return runDialog(dialog, false, {});
}

std::optional<std::string> saveTextDialog(FileKind kind,
                                          const std::string& defaultName,
                                          const std::string& text) {
  if (!ensureGtk()) return std::nullopt;
  GtkWidget* dialog = gtk_file_chooser_dialog_new(
      titleFor(kind, true), nullptr, GTK_FILE_CHOOSER_ACTION_SAVE,
      "Отмена", GTK_RESPONSE_CANCEL, "Сохранить", GTK_RESPONSE_ACCEPT, nullptr);
  addFilters(dialog, kind);
  gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
  gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog),
                                    defaultName.c_str());
  return runDialog(dialog, true, text);
}

}  // namespace webui

#endif  // !_WIN32 && !__APPLE__
