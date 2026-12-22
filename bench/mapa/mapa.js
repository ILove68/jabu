const contagem = new Map();
for (let i = 1; i <= 1000000; i++) {
    const chave = `item${i % 5000}`;
    contagem.set(chave, (contagem.get(chave) ?? 0) + i);
}
let soma = 0;
for (const valor of contagem.values()) soma += valor % 1000;
console.log(`${contagem.size} ${soma}`);
