# Gatito Gris — Mascota de Escritorio (Windows)

Mascota de escritorio estilo Shimeji escrita en **C puro + Win32 API**, diseñada para consumir el mínimo absoluto de RAM y CPU en Windows 10/11.

## Para usar (solo doble clic)
- Ejecuta `dist/Gatito.exe`. No necesita instalación ni archivos externos (los sprites y el icono van incrustados en el ejecutable).
- **Clic izquierdo**: darle mimos (saltito feliz + corazoncitos pixel art).
- **Mantener clic izquierdo y arrastrar**: moverlo por la pantalla mientras aletea.
- **Clic derecho** (sobre el gato o sobre su icono en la bandeja del sistema):
  - Cambiar tamaño (`2x`, `3x`, `4x`, `5x`).
  - `Pausar / Dormir`.
  - `Traer al centro`.
  - `Iniciar con Windows`.
  - `Salir`.

## Documentación de sprites y subacciones
- Consulta [SPRITES_GUIA.md](SPRITES_GUIA.md) para ver la convención de nombres y reglas de acciones base, subacciones (únicas y repetibles) y transiciones de entrada/salida.

## Cómo recompilar
Desde PowerShell en esta carpeta:
```powershell
.\build.ps1
```
Esto regenera `src/sprites.h` y `assets/gato.ico` desde `assets/*.png` y compila `dist/Gatito.exe`.
