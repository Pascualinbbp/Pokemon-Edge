# Actualizaciones

> Cómo se actualiza el juego automáticamente.

`Documentación / El juego`

---

El juego compara el `data/version.json` empaquetado en el `.pkg` con el `version.json` de la última release de [Pokemon-Edge-PS4](https://github.com/Pascualinbbp/Pokemon-Edge-PS4/releases).

En PS4 la búsqueda es automática y no interviene el arranque: unos 90 segundos después de abrir el juego (ya en el menú) un hilo aparte consulta GitHub una sola vez. Si la versión remota es distinta, descarga `PokemonEdge.pkg` y se lo entrega al instalador del sistema (BGFT), que lo muestra en Notificaciones y Descargas e instala el paquete con GoldHEN. No hay botones ni pantallas.

En Windows, el juego sí comprueba la versión al arrancar. Si hay una nueva, el menú ofrece descargarla:


La verificación SSL está desactivada en la PS4 (sin almacén de certificados en OpenOrbis); la descarga es por HTTPS a github.com.

---

Anterior: [Guardado de partidas](06-guardado.md)  |  [Índice](../README.md)  |  Siguiente: [Radio](08-radio.md)
