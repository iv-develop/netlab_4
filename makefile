s:
	g++ -std=c++17 server.cpp -lws2_32 -o server.exe
c:
	g++ -std=c++17 client.cpp -lws2_32 -o client.exe
cr:
	make c
	./client.exe
sr:
	make s
	./server.exe 2000 ./data