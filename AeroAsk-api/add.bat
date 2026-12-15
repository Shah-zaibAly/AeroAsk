@echo off
REM add.bat - add documents to the search engine (run barrels.bat build first).
REM   add.bat json   file.json                     one object, an array, or one object per line (Stack Exchange field names)
REM   add.bat text   file.txt                      line 1 = title, optional "Tags: a, b" line, then the text
REM   add.bat manual "title" "text" "tag1 tag2"    type it in
REM The new document is searchable immediately and is remembered in data\segment\added.jsonl.
add_cli data\segment %*
exit /b %errorlevel%