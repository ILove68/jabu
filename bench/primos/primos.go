package main

import "fmt"

func main() {
	limite := 10000000
	composto := make([]bool, limite+1)
	total := 0
	for i := 2; i <= limite; i++ {
		if !composto[i] {
			total++
			for j := i * i; j <= limite; j += i {
				composto[j] = true
			}
		}
	}
	fmt.Println(total)
}
