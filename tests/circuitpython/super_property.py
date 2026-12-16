# Test that properties and descriptors found through super() are bound to the instance.
# https://github.com/adafruit/circuitpython/issues/8361


class Parent:
    def __init__(self, a, b):
        self.a = a
        self.b = b

    @property
    def prop(self):
        return (self.a, self.b)


class Child(Parent):
    def __init__(self, a, b, c):
        super().__init__(a, b)
        self.c = c

    @property
    def prop(self):
        return (super().prop, self.c)


print(Child(1, 2, 3).prop)


class Descriptor:
    def __get__(self, instance, owner):
        return (type(instance).__name__, owner.__name__)


class Base:
    desc = Descriptor()


class Derived(Base):
    def get_desc(self):
        return super().desc


print(Derived().get_desc())
