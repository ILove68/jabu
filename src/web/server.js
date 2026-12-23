// Runs in QuickJS for each part of a page with <script server>: runs the script, and writes the HTML
// already with the values, so the page arrives ready and works before (or without) the browser's JavaScript.
(function (evalAt) {
  "use strict"
  //@include common.js

  const voids = new Set(["area", "base", "br", "col", "embed", "hr", "img", "input", "link", "meta", "source", "track", "wbr"])
  const entities = { amp: "&", lt: "<", gt: ">", quot: '"', "#39": "'" }
  const unescape = text => text.replace(/&(amp|lt|gt|quot|#39);/g, (_, name) => entities[name])
  const escape = text => text.replace(/[&<>"']/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[c])

  // The HTML the Jabu compiler wrote, as a tree: text, or { tag, attributes, children }.
  const parse = html => {
    const root = { tag: "", attributes: [], children: [] }
    const open = [root]
    const piece = /<!--[\s\S]*?-->|<![^>]*>|<\/([^\s>]+)\s*>|<([a-zA-Z][^\s/>]*)((?:\s+[^\s=>/]+(?:=(?:"[^"]*"|'[^']*'|[^\s>]*))?)*)\s*(\/?)>/g
    let at = 0
    for (let match; (match = piece.exec(html));) {
      const top = open[open.length - 1]
      if (match.index > at) top.children.push(html.slice(at, match.index))
      at = piece.lastIndex
      if (match[1]) {
        const index = open.findLastIndex(node => node.tag === match[1])
        if (index > 0) open.length = index
      } else if (match[2]) {
        const node = { tag: match[2], attributes: [], children: [] }
        for (const [, name, , double, single, bare] of match[3].matchAll(/([^\s=>/]+)(=(?:"([^"]*)"|'([^']*)'|([^\s>]*)))?/g)) {
          const value = double ?? single ?? bare
          node.attributes.push([name, value === undefined ? null : unescape(value)])
        }
        top.children.push(node)
        if (/^(script|style)$/i.test(node.tag)) {
          let end = html.toLowerCase().indexOf("</" + node.tag.toLowerCase(), at)
          if (end < 0) end = html.length
          node.children.push(html.slice(at, end))
          piece.lastIndex = at = end
          open.push(node)
        } else if (!voids.has(node.tag.toLowerCase()) && !match[4]) {
          open.push(node)
        }
      } else {
        top.children.push(match[0])
      }
    }
    if (at < html.length) open[open.length - 1].children.push(html.slice(at))
    return root
  }

  const get = (node, name) => node.attributes.find(attribute => attribute[0] === name)?.[1]
  const without = (node, name) => ({ ...node, attributes: node.attributes.filter(attribute => attribute[0] !== name) })
  const withAttribute = (node, name, value) => ({ ...node, attributes: [...node.attributes, [name, value]] })

  const write = (node, inside = node.children.map(child => typeof child === "string" ? child : write(child)).join("")) => {
    const attributes = node.attributes.map(([name, value]) => value === null ? " " + name : " " + name + '="' + escape(value) + '"').join("")
    return "<" + node.tag + attributes + ">" + (voids.has(node.tag.toLowerCase()) ? "" : inside + "</" + node.tag + ">")
  }

  // page is { state, functions, locals }; locals are the items of the :for around the node
  const render = (node, page) => {
    if (typeof node === "string") return node
    if (get(node, "data-js") !== undefined) return write(node)   // another part, already done
    const value = code => compile(code)(makeScope(page.state, page.functions, page.locals))

    const loop = get(node, ":for")
    if (loop !== undefined) {
      const { item, index, list } = parseFor(loop)
      const when = get(node, ":if")   // with a :for, it chooses the items
      const child = without(without(node, ":for"), ":if")
      const row = withAttribute(child, "js-row", null)
      const rows = Array.from(value(list) ?? [], (one, i) => {
        const locals = { ...page.locals, [item]: one, ...(index && { [index]: i }) }
        if (when !== undefined && !compile(when)(makeScope(page.state, page.functions, locals))) return ""
        return render(row, { ...page, locals })
      })
      return '<template js-for="' + escape(loop) + '"' + (when === undefined ? "" : ' js-when="' + escape(when) + '"') + ">" + write(child) + "</template>" + rows.join("")
    }
    const condition = get(node, ":if")
    if (condition !== undefined) {
      const child = without(node, ":if")
      const row = value(condition) ? render(withAttribute(child, "js-row", null), page) : ""
      return '<template js-if="' + escape(condition) + '">' + write(child) + "</template>" + row
    }

    const result = { ...node, attributes: [...node.attributes] }
    const set = (name, value) => {
      result.attributes = result.attributes.filter(attribute => attribute[0] !== name)
      if (value !== null) result.attributes.push([name, value === "" && name !== "value" ? null : value])
    }
    let inside
    let chosen = page.chosen
    for (const [name, code] of node.attributes) {
      if (name === "js-text") {
        inside = escape(asText(value(code)))
      } else if (name === ":model") {
        const now = value(code)
        const type = get(node, "type")
        if (type === "checkbox") set("checked", now ? "" : null)
        else if (type === "radio") set("checked", get(node, "value") === asText(now) ? "" : null)
        else if (node.tag === "textarea") inside = escape(asText(now))
        else if (node.tag === "select") chosen = asText(now)
        else set("value", asText(now))
      } else if (name.startsWith(":")) {
        const real = name.slice(1)
        let now = asAttribute(real, value(code))
        const fixed = real === "class" ? get(node, "class") : undefined
        if (fixed) {
          set("js-class", fixed)
          now = now ? fixed + " " + now : fixed
        }
        set(real, now)
      }
    }
    if (node.tag === "option" && chosen !== undefined) {
      const own = result.attributes.find(attribute => attribute[0] === "value")?.[1] ?? node.children.join("").trim()
      set("selected", own === chosen ? "" : null)
    }
    inside ??= node.children.map(child => render(child, { ...page, chosen: node.tag === "option" ? undefined : chosen })).join("")
    return write(result, inside)
  }

  return function (html, code, names, data, functions, file, line) {
    const values = JSON.parse(data)
    const start = evalAt("(function (" + names + ") {" + code + "\n})", file, line)
    const state = start(...Object.values(values)) ?? {}
    if (typeof state !== "object" || Array.isArray(state)) throw new TypeError("<script server> must return an object, like { total: 1 }")
    if (typeof state.then === "function") throw new TypeError("<script server> can't be async: get the data in Jabu and pass it, like <script server dados={dados}>")
    const json = JSON.stringify(state, (key, value) => {
      if (typeof value === "function") throw new TypeError("'" + key + "' is a function, and only data goes to the page: write it as js fn " + key + "() { ... }")
      return value
    })

    // what the browser gets, and not what the script had: a Date is text there
    const sent = JSON.parse(json)
    const sources = {}
    const own = {}
    const scope = makeScope(sent, own)
    for (const record of functions.split("\x1e")) {
      if (record === "") continue
      const [at, name, source] = record.split("\x1f")
      sources[name] = (isAsync(source) ? "async " : "") + source
      own[name] = evalAt("(function ($scope) { with ($scope) { return (" + sources[name] + ") } })", file, Number(at))(scope)
    }

    const root = parse(html).children.find(node => typeof node !== "string")
    return render(withAttribute(root, "js-root", null), { state: sent, functions: own, locals: {} })
      .replace(" js-root", () => ' data-js="' + escape(JSON.stringify({ state: sent, functions: sources })) + '"')
  }
})
