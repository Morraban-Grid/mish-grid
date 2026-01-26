#include<stdio.h>
#include<stdlib.h>

long long fibonacci(int n){

	if(n<=1){
	return n;
	}
	
	long long a=0, b=1, c;
	for(int i=2; i<=n; i++){
		c = a+b;
		a = b;
		b = c;
	}
	return b;
}

int main(){

	int n = 45; //valor suficientemente grande para medir tiempo
	long long resultado;

	resultado = fibonacci(n);

	printf("Fibonacci(%d) = %lld\n", n, resultado);
	return 0;
}


























