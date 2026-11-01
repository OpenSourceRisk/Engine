import os

SCHEMA_DIR = os.path.dirname(os.path.abspath(__file__))


def get_schema_dir():
    return SCHEMA_DIR


def list_schemas():
    return sorted(f for f in os.listdir(SCHEMA_DIR) if f.endswith('.xsd'))


def get_schema_path(name):
    if not name.endswith('.xsd'):
        name += '.xsd'
    path = os.path.join(SCHEMA_DIR, name)
    if not os.path.isfile(path):
        raise FileNotFoundError("Schema not found: {}".format(name))
    return path
