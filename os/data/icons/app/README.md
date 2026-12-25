# Application icon glyphs

Line art for application icons whose artwork is not part of the 2010 release and which are drawn in the skin's colour, so that only their shape counts: the tabs of Clock, Contacts, Logs, Messaging, Bluetooth, File Manager and the settings.

* `tabler/` -- outline icons from **Tabler Icons**, MIT licence (`tabler/LICENSE`), vendored verbatim: only the files in use that `../status/tabler/` does not already carry. Source: <https://github.com/tabler/tabler-icons>, **tag v3.52.0**, `icons/outline/<name>.svg`.

Which icon id uses which glyph is the table `APP_ALIASES` in the pdk's `tools/mif_gen.py`; icons that keep their own colour (speed dial, calls, connections, the photo editor) are in `LINE_ALIASES` and are drawn in one light blue. To add one, extend the table and fetch the file at the same tag. The build stages the art as black and rewrites every path to absolute M/L/C/Z, because the icon encoder drops a path with an arc command.
