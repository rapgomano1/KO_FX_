# KO FX 0.1 (código fuente, todavía sin compilar ni probar)

## Opción A: compilar en la nube (sin instalar nada)
1. Crea una cuenta y un repositorio en github.com.
2. Sube el CONTENIDO de esta carpeta, incluida `.github` (está oculta en algunos equipos).
3. Pestaña Actions > "Compilar KO FX" > Run workflow.
4. Al terminar en verde, descarga KO_FX_Setup (instalador) o KO_FX_VST3.

## Opción B: compilar en tu PC
Instala Visual Studio 2022 ("Desarrollo para escritorio con C++"), CMake y Git. Ejecuta `compilar.bat`.
Copia `KO FX.vst3` a `C:\Program Files\Common Files\VST3\`.

## En FL Studio
Options > Manage plugins > Find installed plugins. Carga KO FX en un canal del mixer y pulsa Play.
Los chops repiten el ciclo anterior, así que se oyen a partir del segundo ciclo.

## Incluido
CHOPS (8 pasos forward/reverse), longitud, fade, pitch, mix, output, bypass, generate, undo/redo,
ventana FX con 10 efectos (orden fijo), 500 presets generados por algoritmo, guardar y cargar.

## Pendiente
Los otros 16 efectos, reordenar cadenas, navegador con categorías y favoritos, importar y arrastrar audio,
2X, Dynamic, funciones de IA, MIDI, formas de onda y el acabado visual de tu imagen.
