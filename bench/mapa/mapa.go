package main

import (
	"fmt"
	"strconv"
)

func main() {
	contagem := map[string]int{}
	for i := 1; i <= 1000000; i++ {
		chave := "item" + strconv.Itoa(i%5000)
		contagem[chave] += i
	}
	soma := 0
	for _, valor := range contagem {
		soma += valor % 1000
	}
	fmt.Println(len(contagem), soma)
}
