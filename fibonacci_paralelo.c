#include<stdio.h>
#include<omp.h>

long long fibonacci(int n){

	if(n<=1){
	return n;
	}

	long long a=0, b=1, c;
	for(int i=2; i<=n; i++){
	c = a + b;
	a = b;
	b = c;
	}
	return b;
}

int main(){

	int valores[] = {40, 41, 42, 43, 44, 45};
	int n = sizeof(valores)/sizeof(valores[0]);
	long long resultados[n];

#pragma omp parallel for
	for(int i=0; i<n; i++){
		resultados[i] = fibonacci(valores[i]);
	}

	for(int i=0; i<n; i++){
		printf("Fibonacci(%d) = %lld\n", valores[i], resultados[i]);
	}
	return 0;
}



































































