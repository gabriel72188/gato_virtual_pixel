# Guía de Sprites y Animaciones — Gatito Gris

Este documento define las reglas oficiales de organización, nombres y comportamiento de las animaciones del gatito para que el empaquetador (`tools/pack_sprites.py`) y el motor en C (`src/main.c`) puedan incorporar nuevas acciones y subacciones de forma automática y ordenada.

- **Carpeta donde guardas tus sprites**: `C:\Users\PcVIP\Desktop\gato_gris_pixel`
- **Tamaño por frame**: `31×31` píxeles, fondo transparente, exportado en tira horizontal (PNG RGBA).
- **Orientación por defecto**: mirando a la **izquierda** (el código voltea horizontalmente de forma automática cuando mira o vuela a la derecha; `sentado` mira al frente).

---

## 1. Tipos de animación

| Tipo | Qué es | Cómo se reproduce | Ejemplo |
| :--- | :--- | :--- | :--- |
| **Acción base** | El estado principal del gato. | Se reproduce en bucle normal mientras el gato está en ese estado. | `sentado`, `parado`, `dormir`, `volar` |
| **Subacción Tipo 1 (única / *one-shot*)** | Un gesto puntual dentro de una acción base. | Se dispara al azar cada cierto tiempo, se reproduce **1 vez** y vuelve a la acción base. | `parpadeo`, `mover_cola`, `mover_oreja` |
| **Subacción Tipo 2 (repetible / *loop*)** | Un gesto que dura varios ciclos seguidos. | Al dispararse, se repite un número aleatorio de veces (por defecto **2 a 4 veces**) antes de volver a la acción base. | `lamer_pata`, `rascarse`, `ronronear` |
| **Transición de entrada (`entrada`)** | Frames puente para entrar a una acción o subacción. **Nunca se reproduce sola.** | Se reproduce **siempre antes** de iniciar su acción/subacción. | Levantar la pata hacia la boca antes de `lamer_pata` |
| **Transición de salida (`salida`)** | Frames puente para volver a la acción base (opcional). **Nunca se reproduce sola.** | Se reproduce al terminar la acción/subacción. **Si no existe**, el motor reproduce automáticamente `entrada` en orden inverso (si `entrada` tiene 1 frame, usa ese mismo frame). | Bajar la pata de forma distinta o sacudirla al terminar `lamer_pata` |

---

## 2. Organización en carpetas y convención de nombres

En `Desktop\gato_gris_pixel` puedes organizar **una carpeta por cada acción** (tus archivos `.piskel` pueden convivir en la misma carpeta sin problema; al empaquetar solo se usan los `.png`):

```text
Desktop\gato_gris_pixel\
  ├── sentado\
  │   ├── sentado.png              (acción base)
  │   ├── parpadeo.png             (subacción tipo 1: 1 vez)
  │   ├── lamer_pata-entrada.png   (transición de entrada)
  │   ├── lamer_pata-loop.png      (subacción tipo 2: se repite 2-4 veces)
  │   └── lamer_pata-salida.png    (opcional; si falta, usa entrada al revés)
  ├── dormir\
  │   ├── dormir.png
  │   ├── cola.png
  │   └── pata_izq.png
  ├── parado\
  │   └── parado.png
  └── volar\
      └── volar.png
```

Reglas de formato:
- Todo en **minúsculas**, sin tildes ni espacios.
- Usa **`_`** (guion bajo) para unir palabras (`lamer_pata`, `pata_izq`).
- Usa **`-`** (guion medio) para el rol final: `-loop`, `-entrada`, `-salida`.
- Si una acción base tiene transición propia al empezar o terminar, nómbrala `entrada.png` / `salida.png` (o `<accion>-entrada.png` / `<accion>-salida.png`) dentro de su carpeta.

> [!TIP]
> **¿Cómo se reproduce `sentado-lamer_pata`?**
> 1. El gato está en `sentado.png` (base).
> 2. Decide hacer `lamer_pata`.
> 3. Reproduce `sentado-lamer_pata-entrada.png` (1 vez).
> 4. Reproduce `sentado-lamer_pata-loop.png` entre 2 y 4 veces seguidas.
> 5. Si existe `sentado-lamer_pata-salida.png`, lo reproduce 1 vez; si NO existe, reproduce `sentado-lamer_pata-entrada.png` en orden inverso.
> 6. Vuelve suavemente a `sentado.png`.

---

## 3. Consejos rápidos al dibujar en Piskel

1. **No metas frames de espera repetidos**: dibuja solo los frames activos de cada subacción (el código controla las pausas aleatorias).
2. **Parte siempre del frame 0 de la acción base**: así el cuerpo no "salta" ni 1 píxel al pasar de la base a la subacción.
3. **Transiciones cortas**: normalmente 1 o 2 frames en `-entrada` (y `-salida` si hace falta) bastan para que el movimiento se vea súper natural.
4. **Velocidad (FPS) y rareza**: si alguna subacción necesita una velocidad distinta, repetirse más/menos veces o aparecer más rara vez, indícalo y lo dejamos configurado en el código (o en un pequeño archivo de configuración junto a los sprites).
