const limite = 10000000;
const composto = new Array(limite + 1).fill(false);
let total = 0;
for (let i = 2; i <= limite; i++) {
    if (!composto[i]) {
        total++;
        for (let j = i * i; j <= limite; j += i) composto[j] = true;
    }
}
console.log(total);
