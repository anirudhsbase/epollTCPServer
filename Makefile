BIN = app
FILENAME = valids.txt

all: $(BIN) $(FILENAME)
	./$(BIN) $(FILENAME)

$(BIN): main.o server.o
	gcc -o $@ $^

*.o: *.c server.h
	gcc -c $^

clean:
	rm $(BIN) *.o *.h.gch
