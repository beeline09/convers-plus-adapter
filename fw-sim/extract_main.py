# usage: extract_main.py <main.c> <out dir>
#
# Copies three pieces of the firmware's main.c out verbatim, so that the simulator runs the real code:
#   main_init_user.inc — what main() does before the peripherals are initialised (USER CODE Init)
#   main_init.inc      — what main() does after the peripherals are initialised (USER CODE 2)
#   main_loop.inc      — the body of the endless loop (USER CODE 3)
import sys

src, out = sys.argv[1:]
text = open(src, encoding="utf-8").read()

BEGIN2, END2 = "/* USER CODE BEGIN 2 */", "/* USER CODE END 2 */"
b = text.index(BEGIN2) + len(BEGIN2)
e = text.index(END2)
open(out + "/main_init.inc", "w", encoding="utf-8").write(text[b:e])

BEGINI, ENDI = "/* USER CODE BEGIN Init */", "/* USER CODE END Init */"
b = text.index(BEGINI) + len(BEGINI)
e = text.index(ENDI)
open(out + "/main_init_user.inc", "w", encoding="utf-8").write(text[b:e])

WHILE = "while (1) {"
b = text.index(WHILE) + len(WHILE)
e = text.index("/* USER CODE END 3 */")
body = text[b:e].rstrip()
assert body.endswith("}"), "the body of the main loop does not end with a closing brace"
open(out + "/main_loop.inc", "w", encoding="utf-8").write(body[:-1])
