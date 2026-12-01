const { getStore } = require("@netlify/blobs");
const { decodeBuzzerControl } = require("../../reading-schema");

const STORE_NAME = "sensor-readings";
const NETLIFY_SITE_ID = "86f119f5-5dc8-4ea4-a63e-b7c59937e3d1";
const CONTROL_KEY = "buzzer-control";

function json(body, statusCode = 200) {
  return {
    statusCode,
    headers: {
      "Content-Type": "application/json; charset=utf-8",
      "Cache-Control": "no-store"
    },
    body: JSON.stringify(body)
  };
}

exports.handler = async function handler(event) {
  const token = process.env.NETLIFY_BLOBS_TOKEN;
  if (!token) {
    return json({
      error: "Falta configurar NETLIFY_BLOBS_TOKEN en las variables de entorno del sitio."
    }, 503);
  }

  let store;
  try {
    store = getStore(STORE_NAME, { siteID: NETLIFY_SITE_ID, token });
  } catch (error) {
    console.error("No se pudo abrir Netlify Blobs:", error);
    return json({ error: "No se pudo inicializar Netlify Blobs." }, 503);
  }

  if (event.httpMethod === "GET") {
    try {
      const state = await store.get(CONTROL_KEY, { type: "json" });
      if (!state) return json({ muted: false, revision: 0 });
      if (typeof state.muted !== "boolean" || !Number.isSafeInteger(state.revision)) {
        console.error("El estado guardado del buzzer no es valido.");
        return json({ error: "El estado guardado del buzzer no es valido." }, 503);
      }
      return json({ muted: state.muted, revision: state.revision });
    } catch (error) {
      console.error("No se pudo leer el estado del buzzer:", error);
      return json({ error: "No se pudo leer el estado del buzzer." }, 503);
    }
  }

  if (event.httpMethod !== "POST") {
    return json({ error: "Metodo no permitido." }, 405);
  }

  let payload;
  try {
    payload = JSON.parse(event.body || "{}");
  } catch {
    return json({ error: "JSON invalido." }, 400);
  }
  const control = decodeBuzzerControl(payload);
  if (control.error) return json({ error: control.error }, 400);

  try {
    const previous = await store.get(CONTROL_KEY, { type: "json" });
    if (previous && (
      typeof previous.muted !== "boolean" ||
      !Number.isSafeInteger(previous.revision) ||
      previous.revision >= Number.MAX_SAFE_INTEGER
    )) {
      console.error("El estado guardado del buzzer no es valido.");
      return json({ error: "El estado guardado del buzzer no es valido." }, 503);
    }
    const previousRevision = previous ? previous.revision : 0;
    const state = { muted: control.muted, revision: previousRevision + 1 };
    await store.setJSON(CONTROL_KEY, state);
    return json({ ok: true, ...state });
  } catch (error) {
    console.error("No se pudo guardar el estado del buzzer:", error);
    return json({ error: "No se pudo guardar el estado del buzzer." }, 503);
  }
};
