// The browser's side of <script server>: keeps the page equal to the state. When the state changes,
// only what used that value is updated.
(() => {
  "use strict"
  if (window.jabuJs) return
  window.jabuJs = true
  //@include common.js

  // Reactive state: reading a value inside an effect makes the effect run again when it changes.
  let running = null
  const readers = new WeakMap()
  const proxies = new WeakMap()
  const originals = new WeakMap()
  const original = value => originals.get(value) ?? value
  const waiting = new Set()

  const read = (object, key) => {
    if (!running) return
    if (!readers.has(object)) readers.set(object, new Map())
    const keys = readers.get(object)
    if (!keys.has(key)) keys.set(key, new Set())
    keys.get(key).add(running)
    running.sources.add(keys.get(key))
  }
  const changed = (object, key) => {
    for (const effect of readers.get(object)?.get(key) ?? []) {
      if (waiting.size === 0) queueMicrotask(update)
      waiting.add(effect)
    }
  }
  const update = () => {
    // an effect may wake others; a state that never settles must not freeze the page
    for (let round = 0; waiting.size > 0; round++) {
      if (round === 100) {
        waiting.clear()
        console.error("jabu/web: the page keeps changing the state it depends on")
        return
      }
      const effects = [...waiting]
      waiting.clear()
      for (const effect of effects) if (!effect.stopped) effect.run()
    }
  }

  const reactive = value => {
    if (value === null || typeof value !== "object" || originals.has(value)) return value
    if (!Array.isArray(value) && Object.getPrototypeOf(value) !== Object.prototype) return value   // Date, Map, elements...
    if (!proxies.has(value)) {
      const proxy = new Proxy(value, {
        get(object, key, receiver) {
          if (typeof key !== "symbol" || key === Symbol.iterator) read(object, key)
          return reactive(Reflect.get(object, key, receiver))
        },
        has(object, key) {
          read(object, key)
          return key in object
        },
        ownKeys(object) {
          read(object, "\0keys")
          return Reflect.ownKeys(object)
        },
        set(object, key, next) {
          next = original(next)
          const isNew = !Object.hasOwn(object, key)
          const before = object[key]
          const length = object.length
          object[key] = next
          if (isNew || !Object.is(before, next)) changed(object, key)
          if (isNew) changed(object, "\0keys")
          if (Array.isArray(object) && object.length !== length) {
            changed(object, "length")
            for (let i = object.length; i < length; i++) changed(object, String(i))
          }
          return true
        },
        deleteProperty(object, key) {
          const had = Object.hasOwn(object, key)
          delete object[key]
          if (had) {
            changed(object, key)
            changed(object, "\0keys")
          }
          return true
        },
      })
      proxies.set(value, proxy)
      originals.set(proxy, value)
    }
    return proxies.get(value)
  }

  const forget = effect => {
    for (const source of effect.sources) source.delete(effect)
    effect.sources.clear()
  }
  // owned is the list of effects of a row, stopped when the row leaves the page
  const effect = (owned, run) => {
    const self = {
      sources: new Set(),
      stopped: false,
      run() {
        forget(self)
        const outer = running
        running = self
        try { run() } catch (error) { console.error("jabu/web:", error) } finally { running = outer }
      },
      stop() {
        self.stopped = true
        forget(self)
      },
    }
    owned.push(self)
    self.run()
  }

  // <template js-for> and <template js-if>: the rows are the elements after it
  const rowsOf = (template, page, owned) => {
    while (template.nextElementSibling?.hasAttribute("js-row")) template.nextElementSibling.remove()
    const loop = template.hasAttribute("js-for") ? parseFor(template.getAttribute("js-for")) : null
    const code = loop ? loop.list : template.getAttribute("js-if")
    let rows = []
    const stop = row => {
      row.owned.forEach(one => one.stop())
      row.element.remove()
    }
    owned.push({ stop: () => rows.forEach(row => row.owned.forEach(one => one.stop())) })
    effect(owned, () => {
      const value = compile(code)(makeScope(page.state, page.functions, page.locals))
      const localsOf = (item, i) => loop ? { ...page.locals, [loop.item]: item, ...(loop.index && { [loop.index]: i }) } : page.locals
      const when = template.getAttribute("js-when")   // the :if of the same element chooses the items
      const items = (loop ? Array.from(value ?? []) : value ? [true] : [])
        .map((item, index) => ({ item, index, locals: localsOf(item, index) }))
        .filter(({ locals }) => when === null || compile(when)(makeScope(page.state, page.functions, locals)))
      const outer = running
      running = null   // the rows have effects of their own
      try {
        const next = items.map(({ item, index, locals }, i) => {
          const same = rows[i]
          if (same && same.index === index && original(same.item) === original(item)) return same
          if (same) stop(same)
          const element = template.content.firstElementChild.cloneNode(true)
          element.setAttribute("js-row", "")
          return { element, item, index, locals, owned: [], isNew: true }
        })
        rows.slice(items.length).forEach(stop)
        rows = next
        let last = template
        for (const row of rows) {
          if (last.nextSibling !== row.element) last.after(row.element)
          last = row.element
          if (row.isNew) {
            row.isNew = false
            start(row.element, { ...page, locals: row.locals }, row.owned)
          }
        }
      } finally {
        running = outer
      }
    })
  }

  const model = (element, code, page, owned) => {
    const scope = makeScope(page.state, page.functions, page.locals)
    const isCheck = element.type === "checkbox", isRadio = element.type === "radio"
    effect(owned, () => {
      const value = compile(code)(scope)
      if (isCheck) element.checked = Boolean(value)
      else if (isRadio) element.checked = element.value === asText(value)
      else if (element.value !== asText(value)) element.value = asText(value)
    })
    const write = new Function("$scope", "$value", "with ($scope) { " + code + " = $value }")
    element.addEventListener(isCheck || isRadio || element.tagName === "SELECT" ? "change" : "input", () => {
      const isNumber = element.type === "number" || element.type === "range"
      write(scope, isCheck ? element.checked : isNumber ? (element.value === "" ? null : Number(element.value)) : element.value)
    })
  }

  const listen = (element, name, code, scope) => {
    const [event, ...options] = name.split(".")
    const keys = options.filter(option => option !== "prevent" && option !== "stop")
    element.addEventListener(event, $event => {
      if (keys.length > 0 && !keys.includes($event.key?.toLowerCase())) return
      if (options.includes("prevent")) $event.preventDefault()
      if (options.includes("stop")) $event.stopPropagation()
      compile(code, true)(scope, $event)
    })
  }

  const start = (element, page, owned, isRoot) => {
    if (element.hasAttribute("data-js") && !isRoot) return   // another part, with its own state
    if (element.tagName === "TEMPLATE" && (element.hasAttribute("js-for") || element.hasAttribute("js-if"))) {
      rowsOf(element, page, owned)
      return
    }
    // inside a copied row, the :for and :if are still as they were written
    const loop = element.getAttribute(":for"), condition = element.getAttribute(":if")
    if (loop !== null || condition !== null) {
      const template = document.createElement("template")
      if (loop !== null) template.setAttribute("js-for", loop)
      if (condition !== null) template.setAttribute(loop !== null ? "js-when" : "js-if", condition)
      element.replaceWith(template)
      element.removeAttribute(":for")
      element.removeAttribute(":if")
      template.content.append(element)
      rowsOf(template, page, owned)
      return
    }

    const scope = makeScope(page.state, page.functions, page.locals)
    for (const child of [...element.children]) {
      if (!child.hasAttribute("js-row")) start(child, page, owned)   // the rows start with their <template>
    }
    for (const { name, value: code } of [...element.attributes]) {
      if (name === "js-text") {
        effect(owned, () => { element.textContent = asText(compile(code)(scope)) })
      } else if (name === ":model") {
        model(element, code, page, owned)
      } else if (name.startsWith("@")) {
        listen(element, name.slice(1), code, scope)
      } else if (name.startsWith(":")) {
        const real = name.slice(1)
        const fixed = real === "class" ? element.getAttribute("js-class") ?? element.getAttribute("class") : null
        effect(owned, () => {
          let value = asAttribute(real, compile(code)(scope))
          if (fixed) value = value ? fixed + " " + value : fixed
          if (value === null) element.removeAttribute(real)
          else element.setAttribute(real, value)
          // after someone types or clicks, these only change as properties
          if (real === "value") element.value = value ?? ""
          if (real === "checked" || real === "selected") element[real] = value !== null
        })
      }
    }
  }

  const begin = root => {
    if (root.jabuStarted) return
    root.jabuStarted = true
    const { state, functions } = JSON.parse(root.getAttribute("data-js"))
    const own = {}
    const page = { state: reactive(state), functions: own, locals: {} }
    const scope = makeScope(page.state, own)
    for (const name in functions) own[name] = new Function("$scope", "with ($scope) { return (" + functions[name] + ") }")(scope)
    start(root, page, [], true)
  }
  const find = node => {
    if (node.nodeType !== 1) return
    if (node.hasAttribute("data-js")) begin(node)
    node.querySelectorAll("[data-js]").forEach(begin)
  }

  const everything = () => {
    find(document.documentElement)
    // what HTMX and others put in the page later
    new MutationObserver(changes => changes.forEach(change => change.addedNodes.forEach(find)))
      .observe(document.documentElement, { childList: true, subtree: true })
  }
  if (document.readyState === "loading") document.addEventListener("DOMContentLoaded", everything)
  else everything()
})()
