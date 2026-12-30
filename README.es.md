# Emberwing

*[Read in English](README.md)*

Un experimento para crear un **port nativo a PC** de *The Legend of Spyro: A New Beginning*
(GameCube, 2006) haciendo **vibe coding**.

> ### 🧪 Esto es un experimento de vibe coding
> La mayor parte del código y de la documentación la escribe una IA,
> [Claude Code](https://claude.com/claude-code), dirigida por una persona. La idea es comprobar
> hasta dónde llegan estas herramientas con algo difícil y aprender a usarlas bien. En
> [AI.md](AI.md) explicamos cómo trabajamos, y el [diario](docs/devlog.md) recoge lo que sale bien
> y lo que sale mal.

> ### 🚧 Todavía no se puede jugar
> De momento hay un visor que enseña los personajes y escenarios directamente desde tu disco, y las
> primeras piezas del motor original funcionando en PC. Consulta
> [qué hemos averiguado](docs/feasibility.md) y la [hoja de ruta](docs/roadmap.md).

## Qué buscamos

- **Que sea nativo.** El código del motor funcionando en PC, no un emulador.
- **Cualquier tasa de FPS, de verdad.** 180 FPS o más moviendo el propio reloj del juego, sin
  interpolar frames ni trucos de suavizado. [Cómo funciona](docs/timing.md).
- **Opciones en el menú del propio juego.** Resolución, pantalla completa, VSync, límite de FPS,
  panorámico y más.
- **Packs de texturas 4K.**
- **Código que se pueda mantener.** Legible, con pruebas y documentado.

## Necesitas tu propia copia del juego

Este repositorio **no contiene archivos del juego**, ni los contendrá: ni la imagen del disco, ni
texturas, sonidos o modelos, ni código de su ejecutable. Necesitas una imagen hecha a partir de tu
copia de la **versión USA de GameCube** (`G6SE7D`), en `.ciso`, `.iso` o `.gcm`. Por favor, no la
pidas ni compartas enlaces aquí.

## Compilar

En Windows 10 u 11 necesitas [Git](https://git-scm.com), [CMake](https://cmake.org) 3.25 o
posterior, [Ninja](https://ninja-build.org) y
[Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/) con las
herramientas de C++. Después, en PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File tools\build.ps1
```

Esto configura, compila y pasa las pruebas. La primera vez descarga SDL3.

## Probarlo

Comprueba tu imagen y mira qué hay dentro:

```powershell
.\build\release\tools\extract\ember-extract.exe verify "ruta\a\tu imagen.ciso"
.\build\release\tools\extract\ember-extract.exe extract "ruta\a\tu imagen.ciso" extracted "*.tex"
```

Mira a Spyro, o cualquier otro de los 1.214 modelos:

```powershell
.\build\release\src\app\emberwing.exe "ruta\a\tu imagen.ciso"
.\build\release\src\app\emberwing.exe "ruta\a\tu imagen.ciso" --model A002_Sparx --limit 180
```

Las flechas izquierda y derecha cambian de modelo, el ratón lo gira, su rueda acerca y aleja, y
`Espacio` lo detiene. `L` cambia el límite de FPS, `V` activa o quita el VSync, `F11` la pantalla completa y `Esc` cierra.

## Más información

La documentación técnica está en inglés para que pueda participar más gente:
[arquitectura](docs/architecture.md), [decisiones](docs/decisions.md),
[hoja de ruta](docs/roadmap.md), [reloj](docs/timing.md), [viabilidad](docs/feasibility.md),
[formatos](docs/formats) y
[diario](docs/devlog.md). Si quieres colaborar, empieza por [CONTRIBUTING.md](CONTRIBUTING.md);
puedes escribir en español.

Los créditos y el aviso legal están en el [README en inglés](README.md#credits). El código tiene
licencia [GPL-3.0](LICENSE). Es un proyecto de fans, no oficial y sin relación con los dueños de la
marca Spyro.
