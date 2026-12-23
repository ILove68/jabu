// Used by the server (QuickJS) and by the browser: how the JavaScript of a page is evaluated.

// With await in it, the code runs as async.
const isAsync = code => /\bawait\b/.test(code)

const compiled = new Map()
const compile = (code, isStatement) => {
  const key = (isStatement ? "!" : "=") + code
  if (!compiled.has(key)) {
    compiled.set(key, isStatement
      ? new Function("$scope", "$event", "with ($scope) { return (" + (isAsync(code) ? "async " : "") + "() => { " + code + "\n})() }")
      : new Function("$scope", "with ($scope) { return (" + code + "\n) }"))
  }
  return compiled.get(key)
}

// The names an expression sees: the item of a :for, then the state, then the functions. "this" is it too.
const makeScope = (state, functions, locals) => {
  const find = key => locals && Object.hasOwn(locals, key) ? locals
    : key in state && !(key in Object.prototype) ? state
    : Object.hasOwn(functions, key) ? functions : null
  return new Proxy(Object.create(null), {
    has: (_, key) => find(key) !== null,
    get: (_, key) => key === Symbol.unscopables ? undefined : find(key)?.[key],
    set: (_, key, value) => { (find(key) === locals && locals ? locals : state)[key] = value; return true },
  })
}

const asText = value => value === null || value === undefined ? "" : typeof value === "object" ? JSON.stringify(value) : String(value)

// :class="{ativo: n > 1}", :class="['a', b]" or :class="nome"
const asClasses = value => {
  if (Array.isArray(value)) return value.map(asClasses).filter(Boolean).join(" ")
  if (value && typeof value === "object") return Object.keys(value).filter(name => value[name]).join(" ")
  return value ? String(value) : ""
}

const urlNames = ["href", "src", "action", "formaction", "poster", "data", "xlink:href"]

// The value of a :name="..." attribute: text, or null for no attribute. No "javascript:" addresses.
const asAttribute = (name, value) => {
  if (name.startsWith("on") || name === "srcdoc") return null
  if (name === "class") return asClasses(value) || null
  if (value === null || value === undefined) return null
  if (typeof value === "boolean" && !/^(aria|data)-/.test(name)) return value ? "" : null
  const text = asText(value)
  if (!urlNames.includes(name)) return text
  const scheme = /^([^/?#:]*):/.exec(text.replace(/[\u0000-\u0020]/g, ""))
  return !scheme || ["http", "https", "mailto", "tel"].includes(scheme[1].toLowerCase()) ? text : "#"
}

// "item in itens" or "item, i in itens"
const parseFor = code => {
  const match = /^\s*([\p{L}_$][\p{L}\p{N}_$]*)\s*(?:,\s*([\p{L}_$][\p{L}\p{N}_$]*)\s*)?in\s([\s\S]+)$/u.exec(code)
  if (!match) throw new SyntaxError(':for="' + code + '" must be like "item in itens"')
  return { item: match[1], index: match[2], list: match[3] }
}
