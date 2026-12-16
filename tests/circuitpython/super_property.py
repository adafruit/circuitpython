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

    @classmethod
    def prop_from_class(cls):
        return type(super().prop).__name__


print(Child(1, 2, 3).prop)
# In a classmethod, super().prop is the property itself.
print(Child.prop_from_class())


class Descriptor:
    def __get__(self, instance, owner):
        return (type(instance).__name__, owner.__name__)


class Base:
    desc = Descriptor()


class Derived(Base):
    def get_desc(self):
        return super().desc

    @classmethod
    def get_desc_from_class(cls):
        return super().desc


print(Derived().get_desc())
# In a classmethod, __get__() is passed None and the class.
print(Derived.get_desc_from_class())
