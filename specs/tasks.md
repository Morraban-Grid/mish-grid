# mish-grid — Tareas

Flujo por hito (SDD): **1)** escribir los tests de los `REQ-*` del bloque (deben fallar) → **2)** implementar lo mínimo → **3)** `make san && make test` en verde → **4)** marcar las tareas y pasar al siguiente bloque.

Estado: `[ ]` pendiente · `[x]` hecho. Los requisitos están en `requirements.md`; el diseño en `design.md`.

## Hito 0 — Fundamentos (días 1–2)
- [ ] T-001 Revisar y congelar `requirements.md` y `design.md`.
- [ ] T-002 Estructura de carpetas `src/ include/ tests/` y `.gitignore` (binarios, `*.o`).
- [ ] T-003 `Makefile` con targets `all`, `san`, `test`, `clean` y flags `-std=c11 -Wall -Wextra -Werror -pedantic`. *(NFR-BUILD-01)*
- [ ] T-004 Esqueleto de `tests/run_tests.sh` (helper `check nombre esperado_stdout esperado_status` y reporte de resumen).
- [ ] T-005 README inicial con tabla de trazabilidad vacía.

## Hito 1 — Lexer (días 1–2)
- [ ] T-010 Tests unitarios: REQ-LEX-01…06 (fallan).
- [ ] T-011 `lexer.h`/`lexer.c`: `Token`, `lexer_run`, `tokens_free`.
- [ ] T-012 Operadores pegados, `>>` vs `>`. *(REQ-LEX-01)*
- [ ] T-013 Comillas simples/dobles y escapes. *(REQ-LEX-03/04/05)*
- [ ] T-014 Comilla sin cerrar → error, código 2. *(REQ-LEX-02)*
- [ ] T-015 Línea vacía. *(REQ-LEX-06)*
- [ ] T-016 Verde bajo `make san`.

## Hito 2 — Parser (días 1–2)
- [ ] T-020 Tests unitarios: REQ-PARSE-01…03 (fallan).
- [ ] T-021 `parser.h`/`parser.c`: `Command`, `Redir`, `Pipeline`, `parser_run`, `pipeline_free`.
- [ ] T-022 Validación de errores de sintaxis con mensajes claros. *(REQ-PARSE-01/02)*
- [ ] T-023 `pipeline_free` seguro ante pipelines parciales (rutas de error). *(NFR-MEM-02)*
- [ ] T-024 Verde bajo `make san`.

## Hito 3 — Ejecución simple, builtins y redirecciones (días 3–5)
- [ ] T-030 Tests: REQ-MODE-01…04, REQ-EXEC-01…05, REQ-BI-01…04/07, REQ-REDIR-01/02/04 (fallan).
- [ ] T-031 `main.c`: detección de modo, `-c`, bucle `getline`, liberación por iteración. *(REQ-MODE)*
- [ ] T-032 `exec.c`: `fork` + `execvp`, `waitpid`, códigos 126/127/128+N. *(REQ-EXEC, REQ-SIG-04)*
- [ ] T-033 `builtins.c`: `cd`, `pwd`, `exit`. *(REQ-BI-01…04)*
- [ ] T-034 Redirecciones `<`, `>`, `>>` con guardado/restauración de fds para builtins en padre. *(REQ-REDIR-01/02, REQ-BI-07)*
- [ ] T-035 Orden izquierda→derecha. *(REQ-REDIR-03)*
- [ ] T-036 Verde bajo `make san`.

## Hito 4 — Pipelines (días 6–8)
- [ ] T-040 Tests: REQ-PIPE-01…03 y NFR-FD-01 (fallan).
- [ ] T-041 Creación de N−1 pipes y forks en orden; `dup2` y cierre total de fds. *(REQ-PIPE-02)*
- [ ] T-042 Builtins dentro de pipeline van a hijo. *(REQ-EXEC-05)*
- [ ] T-043 Espera de todos los hijos; estado = último comando. *(REQ-PIPE-03, REQ-EXEC-04)*
- [ ] T-044 Test de fugas de fds vía `/proc/self/fd`. *(NFR-FD-01)*
- [ ] T-045 Pipeline de 16 etapas sin colgarse.
- [ ] T-046 Verde bajo `make san`.

## Hito 5 — Señales, jobs y segundo plano (días 9–11)
- [ ] T-050 Tests: REQ-BG-01…03, REQ-JOB-01/02, REQ-SIG-01…03, REQ-BI-05 (fallan).
- [ ] T-051 `signals.c`: `sigaction` SIGINT y SIGCHLD, banderas `sig_atomic_t`. *(NFR-SIG-01)*
- [ ] T-052 `jobs.c`: tabla de 64, alta/baja, ids. *(REQ-JOB-02)*
- [ ] T-053 Lanzamiento con `&`, mensaje `[id] pid`, `setpgid`. *(REQ-BG-01/02)*
- [ ] T-054 Cosecha en el bucle principal y mensaje `Done`. *(REQ-BG-03, REQ-SIG-02)*
- [ ] T-055 SIGINT en el prompt y en primer plano (estado 130). *(REQ-SIG-01)*
- [ ] T-056 Builtin `jobs`. *(REQ-JOB-01)*
- [ ] T-057 Hijos restauran `SIG_DFL`. *(REQ-SIG-03)*
- [ ] T-058 Test de ausencia de zombis y latencia < 50 ms. *(NFR-PERF-01)*
- [ ] T-059 Verde bajo `make san`.

## Hito 6 — Entorno básico (opcional, días 9–11)
- [ ] T-060 Tests REQ-BI-06 (fallan).
- [ ] T-061 `export VAR=valor` y `unset VAR` con `setenv`/`unsetenv`.

## Hito 7 — Cierre (días 12–14)
- [ ] T-070 Casos borde: líneas muy largas, `\0`, EOF en mitad de comilla, 64+ jobs, pipes con redirecciones cruzadas. *(NFR-ROB-01)*
- [ ] T-071 Ejecutar toda la suite bajo ASan/UBSan y valgrind opcional; cero fugas. *(NFR-MEM-01)*
- [ ] T-072 Auditar handlers: nada no async-signal-safe. *(NFR-SIG-01)*
- [ ] T-073 README: diagrama, uso, tabla REQ → test completa, límites del alcance, demo en terminal. *(NFR-DOC-01)*
- [ ] T-074 Verificar `NFR-TEST-01`: script que comprueba que cada `REQ-*` aparece en algún test.
- [ ] T-075 Etiquetar versión `v0.1.0`.

## Definición de hecho (por tarea y por hito)
1. Los tests del bloque existían y fallaban antes de implementar.
2. Compila sin warnings con los flags de NFR-BUILD-01.
3. `make test` y `make san && make test` pasan.
4. El README (trazabilidad) está actualizado.
