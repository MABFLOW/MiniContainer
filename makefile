NAME    = container
CC      = cc
CFLAGS  = -Wall -Wextra -Werror -Iinclude
SRCS    = src/main.c src/container.c src/child.c src/mounts.c src/cgroups.c
OBJS    = $(SRCS:.c=.o)

all: $(NAME)

$(NAME): $(OBJS)
	$(CC) $(CFLAGS) $(OBJS) -o $(NAME)

%.o: %.c include/container.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS)

fclean: clean
	rm -f $(NAME)

re: fclean all

.PHONY: all clean fclean re