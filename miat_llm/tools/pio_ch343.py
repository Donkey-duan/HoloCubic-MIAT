# PlatformIO extra script (post): upload through tools/esptool_ch343.py instead of esptool.py
import os

Import("env")  # noqa: F821 - provided by PlatformIO
env.Replace(UPLOADER=os.path.join(env.subst("$PROJECT_DIR"), "..", "tools", "esptool_ch343.py"))  # noqa: F821
