# mish-grid — Diseño y arquitectura

## 1. Flujo de datos

```
linea (char *)
   │
   ▼
[lexer]  ──►  Token[] (WORD, PIPE, REDIR_IN, REDIR_OUT, REDIR_APPEND, BG, EOF)
   │
   ▼
[parser] ──►  Pipeline { Command[] cmds, bool background }
   │
   ▼
[exec]   ──►  builtins en proceso padre  |  fork() + dup2() + pipe() + execvp()
   │
   ▼
[jobs/signals] ──► tabla fija de jobs + sigaction(SIGINT, SIGCHLD)
```

Tubería unidireccional de cuatro etapas. Cada etapa devuelve un código de error explícito; ninguna imprime directamente salvo `main` y `exec` (mensajes a stderr).

## 2. Estructura del repositorio

```
mish-grid/
├── src/        main.c lexer.c parser.c exec.c builtins.c signals.c jobs.c
├── include/    lexer.h parser.h exec.h builtins.h signals.h jobs.h
├── tests/      run_tests.sh, unit/ (lexer y parser), cases/ (por REQ-*)
├── specs/      requirements.md design.md tasks.md
├── Makefile    targets: all, san, test, clean
└── README.md
```

## 3. Módulos

| Módulo | Responsabilidad | Cubre |
|---|---|---|
| `main.c` | Instala señales, decide modo (REPL / stdin / `-c`), bucle con `getline`, drena eventos de jobs antes de cada prompt. | REQ-MODE |
| `lexer.c` | Línea → `Token[]`. Máquina de estados: normal, comilla simple, comilla doble, escape. | REQ-LEX |
| `parser.c` | `Token[]` → `Pipeline`. Valida gramática y reporta errores. | REQ-PARSE |
| `exec.c` | Pipes, forks, redirecciones, espera, estado de salida. | REQ-EXEC/PIPE/REDIR |
| `builtins.c` | `cd pwd exit jobs export unset`. | REQ-BI |
| `signals.c` | `sigaction` para SIGINT/SIGCHLD; cola de PIDs cosechados. | REQ-SIG |
| `jobs.c` | Tabla acotada de jobs de segundo plano. | REQ-BG/JOB |

## 4. Estructuras de datos

```c
typedef enum { TOK_WORD, TOK_PIPE, TOK_REDIR_IN, TOK_REDIR_OUT,
               TOK_REDIR_APPEND, TOK_BG, TOK_EOF } TokenKind;

typedef struct { TokenKind kind; char *text; /* solo WORD, heap */ } Token;

typedef enum { REDIR_IN, REDIR_OUT, REDIR_APPEND } RedirKind;
typedef struct { RedirKind kind; char *path; } Redir;

typedef struct {
    char  **argv;     /* terminado en NULL para execvp */
    size_t  argc;
    Redir  *redirs;
    size_t  nredirs;
} Command;

typedef struct {
    Command *cmds;
    size_t   ncmds;
    bool     background;
} Pipeline;

typedef enum { JOB_FREE, JOB_RUNNING, JOB_DONE } JobState;
typedef struct { pid_t pid; int id; JobState state; int status; char *cmdline; } Job;
#define MAX_JOBS 64
```

### Propiedad de memoria
- `lexer_run` devuelve un `Token[]` cuyos `text` pertenecen al array; `tokens_free` los libera.
- `parser_run` **copia** (`strdup`) las palabras al `Pipeline`, de modo que `Pipeline` es dueño de su memoria y puede liberarse sin los tokens.
- Toda estructura vive una iteración del REPL y se libera en `pipeline_free(&pl)` / `tokens_free()` con un único punto de salida (`goto cleanup`) por iteración, incluidas rutas de error.
- `jobs` guarda su propia copia de `cmdline`, liberada al retirar el job.

## 5. Decisiones de diseño clave

### 5.1 Pipes y descriptores
Para N comandos se crean N−1 pipes `[r, w]` **antes** de los forks. Cada hijo hace `dup2` de su extremo de lectura (si i>0) y escritura (si i<N−1) y después cierra **todos** los fds de pipe originales. El padre también cierra todos tras el último fork. Un extremo de escritura abierto en el padre impediría el EOF en `cat`/`grep` y colgaría la shell. Verificación (NFR-FD-01): comparar `/proc/self/fd` antes y después.

### 5.2 Orden de redirecciones
Primero se conectan los pipes, luego se aplican las redirecciones de izquierda a derecha con `open` + `dup2`. Así `cmd > a > b` crea y trunca `a`, y stdout termina en `b`, como en POSIX. Un `open` que falla en un hijo hace `_exit(1)` tras escribir el error; en un builtin en el padre, se restauran los fds guardados con `dup`.

### 5.3 Builtin en padre vs hijo
Un pipeline de un solo comando que sea builtin se ejecuta en el padre (necesario para `cd`, `exit`, `export`), guardando y restaurando stdin/stdout alrededor de las redirecciones. Dentro de un pipeline, todo comando (incluso builtin) va a un hijo, por lo que `cd /tmp | cat` no cambia el directorio del padre.

### 5.4 Señales y async-signal-safety
- **SIGCHLD**: el handler solo hace `child_exited = 1` (`volatile sig_atomic_t`). En el bucle principal, antes de cada prompt, si la bandera está activa se cosecha con `waitpid(-1, &st, WNOHANG)` en bucle y se actualiza `jobs`; los mensajes `[id] Done` se imprimen ahí, nunca en el handler. Se instala con `SA_RESTART | SA_NOCLDSTOP`.
- **SIGINT**: el handler solo activa `sigint_received = 1` (sin `SA_RESTART`, para que `getline` retorne `EINTR`). El REPL descarta la línea parcial, imprime `\n` y reimprime el prompt. Mientras espera a un hijo en primer plano, mish sigue vivo y el hijo (con `SIG_DFL`) muere con la señal → estado 130.
- Los hijos restauran `SIG_DFL` y desbloquean señales antes de `execvp`.
- Para evitar la carrera entre cosecha del handler y espera en primer plano, la espera de un pipeline en primer plano usa `waitpid(pid, …)` sobre PIDs concretos; la cosecha genérica `waitpid(-1)` solo ocurre en el bucle principal y solo consulta jobs de segundo plano.

### 5.5 Jobs en segundo plano
Tabla fija de 64 entradas. `id` es el menor entero libre ≥ 1. Un job se identifica por el PID del último proceso del pipeline; los demás PIDs del pipeline se cosechan igualmente sin ser rastreados. Los jobs en segundo plano ignoran SIGINT (REQ-BG-02) mediante `setpgid(0,0)` en el hijo, de modo que el SIGINT del terminal solo llega al grupo en primer plano.

### 5.6 Códigos de salida
| Situación | Código |
|---|---|
| Éxito | 0 |
| Fallo de redirección / builtin | 1 |
| Error de sintaxis / uso de `exit` inválido | 2 |
| No ejecutable | 126 |
| No encontrado | 127 |
| Terminado por señal N | 128 + N |

### 5.7 Errores
Funciones devuelven `int` (0 = ok, negativo = error) o `NULL`; los mensajes se emiten a stderr con prefijo `mish: `. `perror` solo en el contexto de la syscall fallida.

## 6. Estrategia de pruebas
- **Unitarias** (`tests/unit/`): lexer y parser, compiladas con el módulo bajo prueba; sin fork.
- **Integración** (`tests/run_tests.sh`): alimenta `./mish` por stdin o `-c` y compara stdout, stderr y `$?`. Cada caso se nombra con su `REQ-*`.
- **Sanitizers**: `make san` compila con ASan/UBSan y la suite corre completa sobre ese binario.
- **Descriptores**: test que ejecuta un pipeline y luego `ls /proc/self/fd` dentro de mish para comprobar que no hay fugas.
- **Zombis**: lanza `sleep 0.2 &`, espera y comprueba con `ps` que no hay estado Z.

## 7. Compilación
`CFLAGS = -std=c11 -Wall -Wextra -Werror -pedantic -D_POSIX_C_SOURCE=200809L`; `make san` añade `-fsanitize=address,undefined -g -O0`.
