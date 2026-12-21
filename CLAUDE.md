# Stremio Claude: notas para Claude

App nativa en C (SDL2, GL/GLES2). Ramas y builds:
- `main`: LG webOS (ipk, tag `v<ver>`) y Android TV (tag `android-tv-v<ver>`, se publica solo al subir a main).
- `samsung`: Samsung Tizen (tpk, tag `samsung-v<ver>`).
- `phone`: móviles y tabletas Android (tag `phone-v<ver>`).

## Regla obligatoria: cada cambio sale en Novedades

Todo cambio que llegue a los usuarios (función nueva, arreglo, cambio de comportamiento) se apunta en
**Novedades** dentro de la app (*Ajustes > Acerca de > Novedades*, y la página que sale al abrir una versión
nueva), en el mismo commit que sube la versión. Sin eso no se compila ni se publica.

- `assets/whatsnew.json`: pon `"version"` a la versión nueva y añade cada novedad **arriba** de `items`
  (`{"icon": "wn_new", "title": "...", "text": "..."}`), en inglés, título corto y una o dos frases que un usuario
  entienda (qué cambia para él, no cómo está hecho). Solo se muestran las 8 primeras: las más nuevas primero.
- Traducciones: `assets/i18n/<idioma>.v<ver sin puntos>.json` (p. ej. `es.v172.json`) con cada título y texto
  en inglés como clave. Como mínimo `es`, `fr`, `it` y `pt`.
- Las mismas novedades en las ramas `samsung` y `phone` cuando el cambio llega a ellas (`phone` tiene su propia
  lista: solo lo que aplica al móvil).
- Samsung: su paquete lleva `tizentv/whatsnew.json`, no `assets/whatsnew.json` (tools/build-tpk.sh). Cópialo de
  `assets/whatsnew.json` en la rama `samsung` cada vez, o la tele enseña unas Novedades viejas.
- Además: una línea en `README.md` (lista de novedades, con la versión) y las notas de la release.

## Fallos ya cometidos (no repetirlos)

Regla: **cada fallo nuevo se apunta aquí** (qué pasó y cómo evitarlo), en el mismo commit que lo arregla, en `main`,
`samsung` y `phone`.

- **Novedades sin actualizar** (1.7.0 a 1.7.2 salieron con las de 1.6.7): ver la regla de arriba; sin Novedades no se compila.
- **Novedades viejas en Samsung**: el tpk lleva `tizentv/whatsnew.json` (se había quedado en Stremio Origin 1.2.0).
  Copiarlo de `assets/whatsnew.json` en cada versión de Samsung.
- **Perfil infantil con títulos de adultos** (1.6.0 a 1.7.3): al unir Stremio Origin 1.2.1 se perdió la llamada a
  `board_profile_changed()` al cambiar de persona, y Películas, Series, Explorar, las plataformas y la búsqueda se
  quedaban con lo del perfil anterior. Tras unir cambios de Stremio Origin (o tocar perfiles), comprobar que al pasar a
  un perfil infantil todo se carga de nuevo (`whos_person_refresh` en `src/screens/whos.c`) y que los filtros
  infantiles (`kids_on()`) siguen en Inicio, Películas, Series, Explorar, plataformas y Buscar.
- **"El mejor para esta TV" elegía un 4K que se cortaba** (hasta 1.7.1): se fiaba de las semillas del indexador (84
  anunciadas, 4 conectadas) sin techo. Ahora `p2p_cap` en `src/core/best.c` (0,5 Mb/s por semilla, 30 como máximo hasta
  medir, y lo aprendido en `p2pMbps`). No volver a quitar ese techo ni lo aprendido.
- **Salvapantallas de LG sobre la película**: hay que renovar `registerScreenSaverRequest` (al empezar, al volver al
  frente y cuando la tele lo da de baja) y dar a la ventana exportada la pantalla entera también con bandas negras
  (`is_fitted_full` en `video_webos.c`, Stremio Origin #92). No tocar sin probar una película 2.39:1 en una LG.
- **Logo de la plataforma tapado por su insignia**: el héroe de una página de plataforma va bajo `BADGE_DY` (`board.c`).
- **Workflow con YAML no válido**: un `name:` con dos puntos sin comillas no se ejecuta nunca. Poner comillas.
- **Workflows temporales que se quedan en la rama**: cada push a la rama de trabajo los vuelve a lanzar y rehace los
  borradores con lo que haya en la rama. Quitarlos en cuanto el borrador está hecho.
- **Lo que publica solo**: un push a `main` publica Android TV y uno a `phone` publica el móvil si cambia la versión. No
  subir versión en esas ramas sin el visto bueno del usuario.
- **Versión de un tpk mal leída**: `\bversion=` coincide con `api-version=`; usar `\sversion=`.
- **Desde esta sesión**: `gh release download/create` (GraphQL) y publicar releases dan 403. Descargar con la API REST
  (`gh api -H "Accept: application/octet-stream" repos/.../releases/assets/<id>`) y dejar que el usuario publique.
- **Actions desactivado en PharmaJava/webos** (20-12-2026): ningún push lanzaba nada y no se avisó hasta tarde. Tras cada
  push, comprobar que arranca (`gh api repos/PharmaJava/webos/actions/runs`); si no, pedir al usuario que mire
  Settings → Actions del repo. Activarlo no relanza los push de antes: hace falta un push nuevo (con un cambio real) o
  *Run workflow* (desde aquí da 403; los temporales llevan `workflow_dispatch` y deben estar también en main).
- **Respuestas sin comprobar**: antes de decir que algo falta o está hecho, mirarlo (se dijo que el PR a Stremio Origin
  no llevaba el arreglo del salvapantallas y sí lo llevaba).

## Otras reglas del proyecto

- Antes de compilar o publicar una versión, explica al usuario qué vas a cambiar y espera su visto bueno.
- Versión: `pkg/appinfo.json` (LG y Android TV), `tizentv/tizen-manifest.xml` (Samsung),
  `android-phone/app/build.gradle` (`versionCode` x*10000+y*100+z y `versionName`, móvil).
- LG y Samsung se compilan con un workflow temporal en la rama de trabajo que deja un **borrador** de release;
  el usuario lo publica (LG como Latest, Samsung sin Latest). Después: actualizar la tienda de FreeTV en
  `gh-pages` (el ipk, `apps.json`, `api/apps.json`, `api/apps/tv.stremioorigin.app/manifest.json` y
  `releases/latest.json` con su sha256) y quitar el workflow temporal.
- Nunca imprimir ni sacar secretos (solo dentro de workflows); nunca subir `keys.env`, keystores ni APKs; ver
  `NOTICE-keys.md`.
