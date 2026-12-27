# Passes the build date and time to the source files as COMPILED_AT ("yyyy-mm-dd hh:mm:ss").
# Only the project's own sources get it (projenv), so libraries and the framework are not rebuilt each time.
Import("env", "projenv")
from datetime import datetime

projenv.Append(CPPDEFINES=[("COMPILED_AT", env.StringifyMacro(datetime.now().strftime("%Y-%m-%d %H:%M:%S")))])
