/// @file cp1251.h
/// @brief Чтение файла задания с определением кодировки: UTF-8 или прежняя CP1251 (docs/standart-kodirovok-i-chisel.md).
#pragma once

#include "qtlite.h"

#include <tmctext.h>

namespace tpl {

/// @brief Текст из байтов: с меткой BOM или правильный UTF-8 — UTF-8, иначе CP1251.
inline QString decodeTplBytes(const QByteArray &bytes)
{
    const std::string s = bytes.startsWith("\xEF\xBB\xBF") ? bytes.mid(3).toStdString() : bytes.toStdString();
    if (s.empty())
        return QString();
    return QString::fromStdString(TmcIsUtf8(s.data(), s.size()) ? s : TmcFrom1251(s.c_str()));
}

/// @param[out] text  текст с переводами строк '\n'
/// @return false — файл не открылся.
inline bool readTplFileText(const QString &path, QString *text)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    *text = decodeTplBytes(f.readAll()).remove(QString("\r"));
    return true;
}

} // namespace tpl
