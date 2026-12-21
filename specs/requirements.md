# mish-grid — Requisitos

`mish` es un intérprete de comandos interactivo y no interactivo escrito en C11 sobre llamadas POSIX (`fork`, `execvp`, `pipe`, `dup2`, `waitpid`, `sigaction`). Objetivo: demostrar dominio del ciclo de vida de procesos, descriptores de archivo, señales asíncronas y gestión de memoria sin fugas. No pretende reemplazar a bash/zsh.

Cada requisito tiene un **ID estable** que se mapea 1 a 1 con un test en `tests/run_tests.sh` (ver `tasks.md` y la tabla de trazabilidad del README).

## 1. Requisitos funcionales

### 1.1 Modos de ejecución (REQ-MODE)
| ID | Requisito |
|---|---|
| REQ-MODE-01 | Sin argumentos y con stdin TTY, mish entra en REPL con prompt `mish> `. |
| REQ-MODE-02 | Si stdin no es TTY (script o redirección), lee líneas sin imprimir prompt. |
| REQ-MODE-03 | `mish -c "cmd"` ejecuta `cmd` y termina con su código de salida. |
| REQ-MODE-04 | Con EOF (Ctrl+D) en el REPL, mish termina con el código del último comando. |

### 1.2 Léxico (REQ-LEX)
| ID | Requisito |
|---|---|
| REQ-LEX-01 | Separa operadores `\|`, `<`, `>`, `>>`, `&` aunque no tengan espacios (`ls\|grep foo>out.txt`). |
| REQ-LEX-02 | Una comilla sin cerrar devuelve error de sintaxis, código 2, sin ejecutar nada. |
| REQ-LEX-03 | Comillas simples preservan literalmente su contenido. |
| REQ-LEX-04 | Comillas dobles preservan espacios y operadores; `\` escapa `"` y `\` dentro de ellas. |
| REQ-LEX-05 | `\` fuera de comillas escapa el siguiente carácter (incluidos espacios y operadores). |
| REQ-LEX-06 | Líneas vacías o solo con espacios se ignoran sin error. |

### 1.3 Parser (REQ-PARSE)
| ID | Requisito |
|---|---|
| REQ-PARSE-01 | Errores de sintaxis (`\| ls`, `ls \|`, `ls >`, `ls > > f`, `& ls`) → mensaje claro a stderr, código 2, nada se ejecuta. |
| REQ-PARSE-02 | `&` solo es válido al final de la línea. |
| REQ-PARSE-03 | Construye `Pipeline` con N `Command`, cada uno con `argv` terminado en NULL y sus `Redir`. |

### 1.4 Ejecución y pipelines (REQ-EXEC, REQ-PIPE)
| ID | Requisito |
|---|---|
| REQ-EXEC-01 | Comandos externos se resuelven vía `PATH` con `execvp`. |
| REQ-EXEC-02 | Comando no encontrado → mensaje a stderr y código 127. |
| REQ-EXEC-03 | Comando encontrado pero no ejecutable → código 126. |
| REQ-EXEC-04 | `$?` implícito: el código de salida de un pipeline es el del último comando. |
| REQ-EXEC-05 | Un builtin solo (sin pipe) se ejecuta en el proceso padre; dentro de un pipeline se ejecuta en un hijo. |
| REQ-PIPE-01 | `printf "a\nb\nc\n" \| grep b \| wc -l` imprime `1` y no deja descriptores abiertos. |
| REQ-PIPE-02 | Soporta pipelines de N etapas (N ≥ 2, probado hasta 16 como mínimo). |
| REQ-PIPE-03 | El padre espera a todos los hijos del pipeline en primer plano. |

### 1.5 Redirecciones (REQ-REDIR)
| ID | Requisito |
|---|---|
| REQ-REDIR-01 | Si `open()` falla, solo ese comando falla con código 1 y mensaje a stderr; el prompt continúa. |
| REQ-REDIR-02 | `< f` redirige stdin; `> f` trunca/crea stdout; `>> f` hace append. |
| REQ-REDIR-03 | Las redirecciones se aplican de izquierda a derecha tras conectar los pipes: `cmd > a > b` crea/trunca `a` y deja stdout en `b`. |
| REQ-REDIR-04 | Permisos de creación `0666 & ~umask`. |

### 1.6 Segundo plano y jobs (REQ-BG, REQ-JOB)
| ID | Requisito |
|---|---|
| REQ-BG-01 | `sleep 0.2 &` imprime `[1] <pid>`, devuelve el prompt en < 50 ms y se cosecha al terminar sin quedar en estado Z. |
| REQ-BG-02 | Un job en segundo plano no recibe SIGINT del teclado dirigido a mish. |
| REQ-BG-03 | Al terminar un job, antes del siguiente prompt se imprime `[id] Done  <cmdline>`. |
| REQ-JOB-01 | `jobs` lista los trabajos activos: `[id] Running  <cmdline>`. |
| REQ-JOB-02 | La tabla de jobs es acotada (64 entradas); si se llena, se rechaza lanzar otro con error y código 1. |

### 1.7 Señales (REQ-SIG)
| ID | Requisito |
|---|---|
| REQ-SIG-01 | SIGINT en el padre limpia la línea y reimprime el prompt; en un hijo en primer plano lo termina con estado 130 (128 + SIGINT). |
| REQ-SIG-02 | SIGCHLD cosecha hijos terminados; nunca quedan zombis. |
| REQ-SIG-03 | Los hijos restauran `SIG_DFL` para SIGINT y SIGCHLD antes de `execvp`. |
| REQ-SIG-04 | Un hijo terminado por señal N devuelve estado 128 + N. |

### 1.8 Builtins (REQ-BI)
| ID | Requisito |
|---|---|
| REQ-BI-01 | `cd dir` cambia de directorio y actualiza `PWD`/`OLDPWD`; error → stderr, código 1. |
| REQ-BI-02 | `cd` sin argumentos va a `$HOME`; si `HOME` no está definido, error y código 1. |
| REQ-BI-03 | `pwd` imprime el directorio actual. |
| REQ-BI-04 | `exit [codigo]` termina mish con ese código (0 por defecto; módulo 256); argumento no numérico → error, código 2. |
| REQ-BI-05 | `jobs` (ver REQ-JOB-01). |
| REQ-BI-06 | `export VAR=valor` y `unset VAR` gestionan el entorno heredado por los hijos. |
| REQ-BI-07 | Los builtins respetan redirecciones (`pwd > f`). |

### 1.9 Fuera de alcance (explícito)
Expansión de globs (`*.c`), aritmética `$(())`, expansión de variables `$VAR`, sustitución de comandos, funciones de shell, historial/readline, control de grupos de terminal completo (`tcsetpgrp`), `;`, `&&`, `||`, here-docs. Se documentan en el README.

## 2. Requisitos no funcionales

| ID | Requisito |
|---|---|
| NFR-PORT-01 | C11 sobre POSIX; Linux con gcc como plataforma objetivo (compatible con macOS/clang). |
| NFR-BUILD-01 | Compila limpio con `-std=c11 -Wall -Wextra -Werror -pedantic`. |
| NFR-MEM-01 | Cero fugas y cero errores bajo `-fsanitize=address,undefined` en toda la suite. |
| NFR-MEM-02 | Memoria de Token[] y Pipeline con vida de una iteración del REPL, liberada en `pipeline_free()`, incluidas rutas de error. |
| NFR-FD-01 | Sin fugas de descriptores: tras cada línea, los fds abiertos son los mismos que antes. |
| NFR-SIG-01 | Handlers async-signal-safe: sin `printf`, `malloc` ni manipulación de listas dinámicas; solo `volatile sig_atomic_t` o escritura en ring buffer estático. |
| NFR-PERF-01 | Latencia de lanzamiento de un job en segundo plano < 50 ms. |
| NFR-TEST-01 | Todo `REQ-*` tiene al menos un test automatizado que lo referencia por ID. |
| NFR-DOC-01 | README con diagrama, tabla de trazabilidad REQ → test, demo y límites del alcance. |
| NFR-ROB-01 | Ninguna entrada del usuario provoca crash; líneas de longitud arbitraria (getline). |
