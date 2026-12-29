# Firefox does not offer to send crash reports to Mozilla (its dialog has
# "send" ticked, with the page's address).  Crash data stays in the profile's
# minidumps directory and is not sent.  To get the dialog back, put
# "unset MOZ_CRASHREPORTER_NO_REPORT" in ~/.profile.
: "${MOZ_CRASHREPORTER_NO_REPORT=1}"
export MOZ_CRASHREPORTER_NO_REPORT
