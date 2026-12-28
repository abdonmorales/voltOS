# Firefox does not offer to send crash reports to Mozilla (its dialog has
# "send" ticked, with the page's address).  The crash data stays in the
# profile; about:crashes can still send it.  To get the dialog back, set
# MOZ_CRASHREPORTER_NO_REPORT to an empty value before this runs.
: "${MOZ_CRASHREPORTER_NO_REPORT=1}"
export MOZ_CRASHREPORTER_NO_REPORT
